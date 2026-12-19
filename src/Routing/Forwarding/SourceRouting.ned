//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// Topological source routing (docs/design.md, per-packet routing), the first
// per-packet protocol of the forwarding framework and its acceptance test:
//  - ingress: the path to the destination terminal comes from a path
//    service, by default the central controller (IRoutingPaths: the path its
//    last computation installed, as a path computation element would give
//    it: A. Farrel, J.-P. Vasseur, J. Ash, "A Path Computation Element
//    (PCE)-Based Architecture", RFC 4655, 2006,
//    https://doi.org/10.17487/RFC4655); the header lists the router
//    addresses of every node after the ingress, the destination terminal
//    last, and the packet leaves on the
//    interface towards the first of them;
//  - transit: the node finds its own router address in the list and sends
//    the packet to the next one, over its link to that neighbour (local
//    knowledge: its neighbour view), whatever the routing table says;
//  - egress: nothing (the hook removes the header).
// A packet without the header (e.g. an ICMPv6 error a satellite originates)
// goes by the routing table.
//
// So a packet keeps the path it started on, even when the routes change while
// it is in flight; if a link of that path is gone when it gets there (a
// handover in between), onBrokenPath decides: "drop" (with a reason) or
// "routingTable" (on by the routing table from there).
//
simple SourceRouting like IForwardingProtocol
{
    parameters:
        // the path service, from the network (IRoutingPaths)
        string routingPathsModule = default("routing.controller");

        // 253: a routing type for experiments, B. Fenner, "Experimental Values
        // in IPv4, IPv6, ICMPv4, ICMPv6, UDP, and TCP Headers", RFC 4727, 2006
        // (https://doi.org/10.17487/RFC4727)
        int routingType = default(253);

        string onBrokenPath = default("drop");  // "drop" or "routingTable"

        @display("i=block/routing");
}
