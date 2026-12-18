// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// Measurement.h

#ifndef __NETAIRSAT_MEASUREMENT_H
#define __NETAIRSAT_MEASUREMENT_H

#include <omnetpp.h>

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "inet/common/INETDefs.h"
#include "inet/common/packet/Packet.h"
#include "inet/networklayer/contract/INetfilter.h"

#include "../LinkState/IGlobalLinkView.h"
#include "../Addressing/IAddressPlan.h"
#include "../Central/IRoutingPaths.h"

using namespace omnetpp;

namespace inet { class Ipv6RoutingTable; }

class Measurement;

//
// The observing hook of one node (an object, not a module), see Measurement.ned.
//
class MeasurementHook : public inet::NetfilterBase::HookBase
{
  public:
    Measurement *owner = nullptr;
    int node = -1;
    bool ipv6 = false;          // registered with the node's Ipv6, not its Ipv4

    virtual Result datagramPreRoutingHook(inet::Packet *datagram) override;
    virtual Result datagramForwardHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramPostRoutingHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalInHook(inet::Packet *datagram) override;
    virtual Result datagramLocalOutHook(inet::Packet *datagram) override;
};

//
// The fate of every IPv4 and IPv6 datagram between terminals, see Measurement.ned.
//
class Measurement : public cSimpleModule, public cListener
{
  protected:
    // a datagram on its way
    struct Record
    {
        int source = -1;            // node ids: the sending and receiving node (a terminal
        int destination = -1;       // or a node of the site behind one)
        int sourceTerminal = -1;    // the terminals owning the source and destination
        int destinationTerminal = -1;   // addresses, where the datagram enters and leaves the constellation
        std::string name;           // packet name without its sequence number
        simtime_t sent;
        std::vector<int> hops;      // the nodes it reached, its source first
        simtime_t lastHopTime;
        std::vector<int> intended;  // the control plane's path at its origination (empty: none)
        double intendedDelay = -1;
        bool unroutable = false;    // IPv6: no route at its last node (INET drops it without
                                    // a packetDropped signal)
    };

    // traffic of one kind (packet name without sequence numbers) between a
    // pair of terminals
    struct FlowKey
    {
        int source;
        int destination;
        std::string kind;

        bool operator<(const FlowKey& other) const
        {
            if (source != other.source)
                return source < other.source;
            if (destination != other.destination)
                return destination < other.destination;
            return kind < other.kind;
        }
    };

    struct Flow
    {
        long sent = 0;
        long delivered = 0;
        long deliveredElsewhere = 0;
        long dropped = 0;
        std::map<std::string, long> drops;      // "<reason> at <place>" -> count
        long lostAtHandover = 0;
        long lostWithoutTrace = 0;
        long inFlightAtEnd = 0;
        long withoutIntendedPath = 0;           // no path by the control plane at origination
        long pathAsIntended = 0;
        long pathNotAsIntended = 0;
        long throughOtherTerminal = 0;          // delivered over a terminal other than its two
        long throughEndpoint = 0;               // ... of which over one in mode "endpoint" (must be 0)
        std::map<int, long> relays;             // relaying terminal -> datagrams
        cStdDev delay;                          // one-way, s
        cStdDev delayExcess;                    // above the intended path's propagation delay, s
        cStdDev hops;
        cOutVector *delayVector = nullptr;
        cOutVector *hopsVector = nullptr;
    };

    // over all flows, to compare runs
    struct Totals
    {
        long sent = 0, delivered = 0, dropped = 0, lostAtHandover = 0, inFlightAtEnd = 0, lostWithoutTrace = 0;
        long pathAsIntended = 0, pathNotAsIntended = 0, throughOtherTerminal = 0;
        double delaySum = 0, delayMax = 0, hopsSum = 0, excessSum = 0;
        long delayCount = 0, excessCount = 0;
    };

    IGlobalLinkView *view = nullptr;
    IAddressPlan *plan = nullptr;
    IRoutingPaths *routing = nullptr;

    std::vector<MeasurementHook *> hooks;

    // node ids: the link state view's nodes (satellites, terminals) first,
    // then the other network nodes with IPv4 or IPv6 (the sites behind the
    // terminals)
    int numViewNodes = 0;
    std::vector<cModule *> otherNodes;
    std::map<const cModule *, int> otherNodeIds;

    // every IPv4 address and every IPv6 address but link-local ones of
    // every node -> its node id
    std::unordered_map<uint32_t, int> addressOwner;
    std::map<inet::Ipv6Address, int> addressOwner6;

    // node id -> the terminal whose prefix the node is in (a terminal itself,
    // the terminal of a site node's addresses), -1: none (satellites)
    std::vector<int> homeTerminals;

    // node id -> its IPv6 routing table (nullptr: none, or the node has the
    // forwarding framework, whose protocol decides instead)
    std::vector<inet::Ipv6RoutingTable *> tables6;

    // the terminals' prefixes, for finding a datagram's destination terminal
    std::vector<std::pair<Ipv4Prefix, int>> prefixes;
    std::vector<std::pair<Ipv6Prefix, int>> prefixes6;

    std::unordered_map<long, Record> records;   // by tree id
    std::map<FlowKey, Flow> flows;

    // per terminal node: the times its GSLs changed
    std::map<int, std::vector<simtime_t>> gslChanges;

    std::vector<std::string> lostList;          // lost without a trace, described

    simtime_t handoverWindow;
    simtime_t inFlightWindow;
    bool recordDelays = true;
    bool recordHops = true;
    int listLimit = 50;

    cMessage *startTimer = nullptr;

    simsignal_t packetDroppedSignal;
    simsignal_t linkChangedSignal;

  public:
    virtual ~Measurement();

    // from the hooks
    void originated(int node, inet::Packet *packet, bool ipv6);
    void arrived(int node, inet::Packet *packet, bool ipv6);
    void delivered(int node, inet::Packet *packet);

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    using cListener::receiveSignal;
    virtual void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;
    virtual void receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details) override;

    void start();

    // the terminal node owning an IPv4 address (by its prefixes), -1: none
    int terminalOf(const inet::Ipv4Address& address) const;
    int terminalOf(const inet::Ipv6Address& address) const;

    bool isTerminal(int node) const { return node >= 0 && node < numViewNodes && view->getNode(node).isTerminal(); }
    bool isSatellite(int node) const { return node >= 0 && node < numViewNodes && view->getNode(node).isSatellite(); }

    // the node id of a network node module, -1: none
    int nodeIdOf(const cModule *module) const;

    // whether the node's Ipv6 will find no route for the datagram (neither
    // local nor multicast, no route in its table): INET's Ipv6 then answers
    // with an ICMPv6 error and deletes the datagram without a packetDropped
    // signal, unlike Ipv4
    bool unroutable6(int node, inet::Packet *packet) const;

    // where a datagram was dropped, relative to its terminals
    std::string placeOf(const Record& record, int node) const;

    Flow& flow(const Record& record);
    std::string nodeName(int node) const;
    std::string flowName(const FlowKey& key) const;
    bool gslChangedWithin(int node, simtime_t from, simtime_t to) const;

    Totals totals() const;
    void writeSummary(const char *fileName);
};

#endif
