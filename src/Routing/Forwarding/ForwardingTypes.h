// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ForwardingTypes.h

#ifndef __NETAIRSAT_FORWARDINGTYPES_H
#define __NETAIRSAT_FORWARDINGTYPES_H

#include <omnetpp.h>

#include <vector>

#include "inet/networklayer/contract/ipv6/Ipv6Address.h"

#include "../LinkState/LinkStateTypes.h"

using namespace omnetpp;

class INeighbourView;
class IGlobalLinkView;
class IAddressPlan;
class IHeaderCarrier;

//
// The types of the forwarding framework for per-packet protocols
// (docs/design.md, per-packet routing).
//

// where a packet is, relative to the constellation, at the node deciding
enum class ForwardingStage
{
    INGRESS,    // a terminal, the packet from itself or its site, entering the constellation
    TRANSIT,    // a satellite, or a terminal in mode "router" relaying between its GSLs
    EGRESS      // a terminal, the packet for its own prefixes, leaving the constellation
};

inline const char *forwardingStageName(ForwardingStage stage)
{
    switch (stage)
    {
        case ForwardingStage::INGRESS: return "ingress";
        case ForwardingStage::TRANSIT: return "transit";
        case ForwardingStage::EGRESS: return "egress";
    }
    return "?";
}

// the routing header's contents, independent of its encoding (the carrier's):
// a protocol's routing type and a list of IPv6 addresses (segments), e.g. the
// nodes of a source route or a GCR checkpoint list, and how many are left
struct RoutingSegments
{
    int type = 253;                         // routing type (253: experimental, RFC 4727)
    std::vector<inet::Ipv6Address> segments;
    int segmentsLeft = 0;
};

// what a protocol gets for one decision
struct ForwardingContext
{
    ForwardingStage stage = ForwardingStage::TRANSIT;
    int node = -1;                          // this node's index in the link state view
    const NodeInfo *self = nullptr;         // its role, mode, interfaces
    simtime_t now;
    int arrivalInterfaceId = -1;            // -1: originated here
    int sourceTerminal = -1;                // the terminals owning the source and
    int destinationTerminal = -1;           // destination addresses (-1: none)

    // local knowledge: this node's neighbours
    const INeighbourView *neighbours = nullptr;

    // global knowledge, for protocols that compute at the ingress (and to name
    // nodes); a protocol deciding locally in transit leaves it alone
    const IGlobalLinkView *view = nullptr;
    const IAddressPlan *plan = nullptr;

    // reads and writes the protocol's routing header
    IHeaderCarrier *carrier = nullptr;
};

// what the protocol decides; the forwarding hook carries it out
struct ForwardingDecision
{
    enum Action
    {
        USE_ROUTING_TABLE,  // forward (or deliver) by the node's routing table
        SEND,               // send on interfaceIds[0], bypassing the routing table
        REPLICATE,          // send copies on all interfaceIds (not implemented yet)
        DROP                // drop, with dropReason
    };

    Action action = USE_ROUTING_TABLE;
    std::vector<int> interfaceIds;
    simtime_t processingDelay = SIMTIME_ZERO;  // held this long before going on
    const char *dropReason = nullptr;

    static ForwardingDecision routingTable() { return ForwardingDecision(); }

    static ForwardingDecision send(int interfaceId)
    {
        ForwardingDecision decision;
        decision.action = SEND;
        decision.interfaceIds.push_back(interfaceId);
        return decision;
    }

    static ForwardingDecision drop(const char *reason)
    {
        ForwardingDecision decision;
        decision.action = DROP;
        decision.dropReason = reason;
        return decision;
    }
};

#endif
