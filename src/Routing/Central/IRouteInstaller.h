// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IRouteInstaller.h

#ifndef __NETAIRSAT_IROUTEINSTALLER_H
#define __NETAIRSAT_IROUTEINSTALLER_H

#include "RoutingGraph.h"
#include "../LinkState/IGlobalLinkView.h"
#include "../Addressing/IAddressPlan.h"

//
// Turns the central route computation into routing table entries of one
// address family (docs/design.md, table-based routing): per node one route per
// prefix of every destination terminal, over the interface of the computed
// edge, without a gateway (all links are point-to-point). An installer owns
// only the routes it created, and compares with the tables' actual content on
// every installation (INET may delete routes, e.g. IPv6 on a carrier loss).
//
class IRouteInstaller
{
  public:
    struct Result
    {
        long added = 0;
        long changed = 0;
        long removed = 0;
        long unchanged = 0;
    };

    virtual ~IRouteInstaller() {}

    virtual Result install(const RoutingGraph& graph, const NextHops& hops,
                           const IGlobalLinkView& view, const IAddressPlan& plan) = 0;

    // the interface a node's routing table actually forwards a packet for the
    // destination terminal's router address on, -1: none (for the checks)
    virtual int lookup(int node, int destination, const IGlobalLinkView& view, const IAddressPlan& plan) = 0;

    // whether any node has a routing table of this family (e.g. no IPv6
    // anywhere with hasIpv6 = false: nothing to install or check)
    virtual bool hasTables(const IGlobalLinkView& view) = 0;

    // the address family, for logs: "ipv4", "ipv6"
    virtual const char *getFamily() const = 0;
};

#endif
