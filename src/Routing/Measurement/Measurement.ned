//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Measurement;

//
// The protocol-agnostic measurements of the routing (docs/design.md,
// measurement): the fate of every IPv4 and IPv6 datagram from one terminal's
// prefix to another's, i.e. between terminals and the sites behind them,
// whatever application sent it (pings, UDP, TCP, ...) and whatever routes it:
//
//  - an observing netfilter hook on every node with IPv4, and one on every
//    node with IPv6 (satellites, terminals, the hosts and routers of the
//    sites), sees the datagram leave
//    its sender (local-out), arrive at every node on its way (prerouting)
//    and reach its receiver (local-in); the
//    datagram is followed by its OMNeT++ tree id, which stays the same over
//    all hops; nothing is added to the packet;
//  - INET's packetDropped signal ends it with a reason and a place;
//  - at its origination the control plane's path between the two terminals
//    (IRoutingPaths, the central controller) is noted; at its delivery the
//    part of the actual path from the one terminal to the other and the
//    one-way delay are compared with it (same path or not, delay above the
//    path's propagation delay), and a path over a third terminal is counted
//    (throughOtherTerminal, per relaying terminal; throughEndpoint, over a
//    terminal in mode "endpoint", must be 0: only terminals in mode
//    "router" may relay);
//  - a datagram that neither arrives nor is dropped is "in flight at the end"
//    if it left less than inFlightWindow before the end, "lost at a
//    handover" if a GSL of a terminal involved (its source, its destination,
//    or its last node) changed within handoverWindow after its last hop
//    (frames in flight on a link cut by a handover: INET reports nothing for
//    them, probe P2b), and else "lost without a trace", listed with its
//    last hop.
//
// Per flow (traffic of one kind, the packet name without sequence numbers,
// e.g. "ping", "ping-reply", "UdpBasicAppData", prefixed with "IPv6 " for
// IPv6 datagrams, between a pair of terminals)
// at the end: scalars (sent,
// delivered, dropped per reason and place, lost at handovers, lost without a
// trace, in flight, paths as computed or not, delays), a vector of the
// one-way delays (recordDelays), a vector of the hops (recordHops: the links
// each delivered datagram crossed, at its arrival), and a plain-text summary of all flows
// (summaryFile). "Reliable" in the sense of docs/design.md: delivered +
// dropped with a reason + lost at handovers + in flight = sent, nothing lost
// without a trace.
//
simple Measurement
{
    parameters:
        string linkStateModule = default("^.linkState");
        string addressingModule = default("^.addressing");

        // the control plane's intended paths (IRoutingPaths); empty or not
        // found: no comparison
        string routingModule = default("^.routing.controller");

        // the hooks' netfilter priority (after other hooks at the same point)
        int hookPriority = default(1000000);

        bool recordDelays = default(true);
        bool recordHops = default(true);

        double handoverWindow @unit(s) = default(100ms);
        double inFlightWindow @unit(s) = default(1s);

        // lost-without-a-trace datagrams listed one by one in the summary
        int listLimit = default(50);

        string summaryFile = default("");

        @display("i=block/timer");
}
