// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// AddressPlan.h

#ifndef __NETAIRSAT_ADDRESSPLAN_H
#define __NETAIRSAT_ADDRESSPLAN_H

#include <omnetpp.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "IAddressPlan.h"

namespace inet { class NetworkInterface; }

using namespace omnetpp;

//
// The addressing of the routing, see AddressPlan.ned.
//
class AddressPlan : public cSimpleModule, public IAddressPlan
{
  protected:
    struct NodeAddresses
    {
        cModule *module = nullptr;
        bool satellite = false;
        int index = -1;                     // satellites: in sat[]; terminals: terminalIndex
        std::vector<Ipv4Prefix> prefixes;
        std::vector<Ipv6Prefix> prefixes6;
        inet::Ipv4Address routerAddress;
        inet::Ipv6Address routerAddress6;
    };

    std::vector<NodeAddresses> nodes;
    std::map<const cModule *, size_t> nodeOf;

    // the shared lookups: the terminals' prefixes by (length, network
    // address), the lengths in use (longest first), the router addresses
    std::map<std::pair<int, inet::Ipv4Address>, const cModule *> terminalByPrefix;
    std::map<std::pair<int, inet::Ipv6Address>, const cModule *> terminalByPrefix6;
    std::set<int, std::greater<int>> prefixLengths;
    std::set<int, std::greater<int>> prefixLengths6;
    std::map<inet::Ipv6Address, const cModule *> nodeByRouterAddress6;

    Ipv4Prefix satelliteBase;
    Ipv6Prefix satelliteBase6;

    // the gate vectors whose interfaces carry the node's router address
    // (unnumberedGates): the GSLs
    std::set<std::string> unnumberedGates;

    std::string firstProblem;               // of the check, for its error message

    const std::vector<Ipv4Prefix> noPrefixes;
    const std::vector<Ipv6Prefix> noPrefixes6;

  public:
    // IAddressPlan
    virtual const std::vector<Ipv4Prefix>& getPrefixes(const cModule *node) const override;
    virtual const std::vector<Ipv6Prefix>& getPrefixes6(const cModule *node) const override;
    virtual inet::Ipv4Address getRouterAddress(const cModule *node) const override;
    virtual inet::Ipv6Address getRouterAddress6(const cModule *node) const override;
    virtual const cModule *findTerminal(const inet::Ipv4Address& address) const override;
    virtual const cModule *findTerminal(const inet::Ipv6Address& address) const override;
    virtual const cModule *findNodeByRouterAddress6(const inet::Ipv6Address& address) const override;

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;

    void plan();
    void assign();
    void assignIsls();
    long checkAddresses();

    const NodeAddresses *find(const cModule *node) const;

    // the unnumbered interfaces of a node: those behind its gates of the
    // unnumberedGates vectors (gslg)
    std::vector<inet::NetworkInterface *> unnumberedInterfaces(cModule *node) const;
};

#endif
