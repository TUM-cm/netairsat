//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// A DRA-like protocol (docs/design.md, per-packet routing), after the
// Datagram Routing Algorithm of E. Ekici, I. F. Akyildiz, M. D. Bender, "A
// Distributed Routing Algorithm for Datagram Traffic in LEO Satellite
// Networks", IEEE/ACM Transactions on Networking 9(2), 2001
// (https://doi.org/10.1109/90.917071): the satellites decide hop by hop on
// the logical grid of the constellation (orbit, slot), with local knowledge
// only, no routing tables and no central paths.
//
//  - ingress: the destination terminal's current satellites come from an
//    oracle (the global view's GSLs: the destination's logical location, as
//    DRA assumes it known); the target is the one closest in the grid to one
//    of the ingress's own satellites, and the packet leaves towards that
//    satellite. The header holds two segments: the target satellite and the
//    destination terminal;
//  - transit, at a satellite: with a GSL to the destination terminal, deliver
//    over it. Otherwise move one step closer to the target in the grid: the
//    neighbour over an inter-satellite link with the smallest grid distance
//    to the target, if smaller than this satellite's own; among equals the
//    shortest link. The grid distance is the number of orbits plus the number
//    of slots between the two, both counted around the ring (the shorter
//    way), as on a torus;
//  - the destination moved: if the target no longer serves the destination
//    (a handover while the packet was in flight), the satellite picks the
//    destination's current satellite closest to itself and updates the
//    header (segments left counts these retargets, at most maxRetargets);
//  - no neighbour closer (a hole in the grid, the wrap-around of the orbits
//    where the torus does not fit, too many retargets): onNoProgress, by
//    default "routingTable": the packet is marked (segments left 255) and
//    goes on by the routing tables from there, so it cannot oscillate
//    between greedy and table hops; or "drop".
//
// The destination's location is an oracle here (exact and instant); there is
// no location service with its own traffic and stale answers. Segments left
// holds the retargets (255: given up), not what RFC 8200 means by it (S.
// Deering, R. Hinden, "Internet Protocol, Version 6 (IPv6) Specification",
// RFC 8200, 2017, https://doi.org/10.17487/RFC8200); see docs/design.md, the
// carrier.
//
simple DraRouting like IForwardingProtocol
{
    parameters:
        // 254: the other routing type for experiments (RFC 4727, see
        // SourceRouting, which uses 253)
        int routingType = default(254);
        int maxRetargets = default(3);
        string onNoProgress = default("routingTable");  // "routingTable" or "drop"

        @display("i=block/routing");
}
