// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ForwardingHook.h

#ifndef __NETAIRSAT_FORWARDINGHOOK_H
#define __NETAIRSAT_FORWARDINGHOOK_H

#include <omnetpp.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "inet/common/INETDefs.h"
#include "inet/common/packet/Packet.h"
#include "inet/networklayer/contract/INetfilter.h"

#include "../Addressing/IAddressPlan.h"
#include "../LinkState/IGlobalLinkView.h"
#include "../LinkState/INeighbourView.h"
#include "IDropReasonSource.h"
#include "IForwardingProtocol.h"
#include "IHeaderCarrier.h"

using namespace omnetpp;

namespace inet { class Ipv6RoutingTable; class Protocol; }

class ForwardingHook;

//
// The IPv4 side of ForwardingHook (encapsulateIpv4): a prerouting hook of the
// node's Ipv4, an object of its own as one hook object serves one family.
//
class ForwardingIpv4Hook : public inet::NetfilterBase::HookBase
{
  public:
    ForwardingHook *owner = nullptr;

    virtual Result datagramPreRoutingHook(inet::Packet *datagram) override;
    virtual Result datagramForwardHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramPostRoutingHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalInHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalOutHook(inet::Packet *datagram) override { return ACCEPT; }
};

//
// See ForwardingHook.ned.
//
class ForwardingHook : public cSimpleModule, public inet::NetfilterBase::HookBase, public IDropReasonSource
{
    friend class ForwardingIpv4Hook;

  protected:
    inet::INetfilter *netfilter = nullptr;
    inet::INetfilter *netfilter4 = nullptr;
    ForwardingIpv4Hook ipv4Hook;
    bool encapsulateIpv4 = false;
    short outerHopLimit = 255;
    cModule *nodeModule = nullptr;
    inet::Ipv6RoutingTable *routingTable = nullptr;

    IGlobalLinkView *view = nullptr;
    IAddressPlan *plan = nullptr;
    INeighbourView *neighbours = nullptr;
    IForwardingProtocol *protocol = nullptr;
    IHeaderCarrier *carrier = nullptr;

    // the gate vectors of the links between nodes (constellationGates)
    std::set<std::string> constellationGates;

    // found at the first packet (the link state view knows its nodes only
    // at the end of initialization)
    bool started = false;
    int node = -1;
    std::set<int> constellationInterfaces;  // this node's interfaces towards the constellation

    // held datagrams (owned by Ipv6) by their reinjection timer
    std::map<cMessage *, const inet::Packet *> held;

    const char *dropReason = nullptr;

    // statistics
    long stageCounts[3] = {0, 0, 0};
    long sent = 0;
    long byRoutingTable = 0;
    long encapsulated = 0;
    long decapsulated = 0;
    std::map<std::string, long> drops;

    simsignal_t packetDroppedSignal;
    simsignal_t headerBytesSignal;

  public:
    virtual ~ForwardingHook();

    virtual Result datagramPreRoutingHook(inet::Packet *datagram) override { return handle(datagram, false); }
    virtual Result datagramForwardHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramPostRoutingHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalInHook(inet::Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalOutHook(inet::Packet *datagram) override { return handle(datagram, true); }

    virtual const char *getDropReason() const override { return dropReason; }

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    void start();
    Result handle(inet::Packet *packet, bool localOut);

    // the terminal owning an address by its prefixes (the address plan's
    // lookup), as a node of the link state view, -1: none
    int terminalOf(const inet::Ipv6Address& address) const;
    int terminalOf(const inet::Ipv4Address& address) const;

    // IPv4 in IPv6 (encapsulateIpv4): a site's IPv4 datagram wrapped at the
    // ingress terminal, unwrapped at the egress; both fed back into the node
    Result handleIpv4(inet::Packet *packet);
    void decapsulate(inet::Packet *packet);
    void feedBack(inet::Packet *packet, const inet::Protocol *protocol);

    Result carryOut(inet::Packet *packet, const ForwardingDecision& decision);
    Result drop(inet::Packet *packet, const char *reason);
};

#endif
