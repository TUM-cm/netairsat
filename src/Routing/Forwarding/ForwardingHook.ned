//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// The mechanism of the forwarding framework (docs/design.md, per-packet routing), the hook of Forwarding: a netfilter hook of the node's Ipv6 at
// prerouting (packets arriving) and local-out (packets the node originates).
// Not at forward: Ipv6 ignores an interface set there (probe P8).
//
// "Over a GSL" below means over any link of the constellation: the
// interfaces behind the gate vectors of constellationGates (by default the
// GSLs, gslg).
//
// For every IPv6 datagram that is neither multicast nor link-local it finds
// the stage at this node:
//  - ingress: at a terminal, originated by it or arriving from its site (not
//    over a GSL), for another terminal's prefixes;
//  - transit: at a satellite (not for the satellite itself), or at a terminal
//    arriving over a GSL for another terminal's prefixes; a terminal in mode
//    "endpoint" drops those ("transit at an endpoint");
//  - egress: at a terminal, arriving over a GSL, for its own prefixes;
//    the routing header is removed (it never leaves the constellation);
// anything else (a node's own traffic to itself or its site, a satellite's
// own packets) goes by the routing tables untouched.
//
// It asks the protocol and carries out its decision: by the routing table
// (any interface request removed), send on an interface (INET's interface
// request, so Ipv6 skips its table and destination cache; probe P8), drop
// (with a packetDropped signal, the reason counted and named to the
// measurement: Ipv6 deletes a dropped datagram without one), or any of these
// after a processing delay (the datagram held and reinjected). Replication
// is not implemented yet.
//
// Its priority puts it after the measurement's hook (1000000), so the
// measurement sees every hop even of a datagram held here (a reinjected
// datagram skips the later hooks).
//
// IPv4 traffic of a site (encapsulateIpv4): a terminal wraps every
// IPv4 datagram arriving from its site (not over a GSL) for another
// terminal's IPv4 prefixes into an outer IPv6 header, from its own router
// address to the other terminal's (next header 4, IPv4), and feeds it back
// into the node through the network-layer dispatcher (nl) as if it had
// arrived on the same interface (lowerOut; probe P8g fed copies into the
// link-layer one, li, which in a node with Ethernet interfaces may hand an
// IPv4 indication to the Ethernet layer instead): its Ipv6 then
// takes it like any IPv6 datagram from the site, so this hook's ingress and
// the protocol (e.g. a source route) apply to it. The egress terminal, the
// outer destination, takes the outer header off and feeds the IPv4 datagram
// back the same way, to its Ipv4, which forwards it into its site: plain
// IPv4 on both ends, IPv4 in IPv6 across the constellation. The datagram
// keeps its tree id, so the measurement follows it end to end. A terminal's
// own IPv4 traffic (local-out) is not encapsulated: it keeps the routing
// tables.
//
simple ForwardingHook
{
    parameters:
        string linkStateModule = default("^.^.^.linkState");
        string addressingModule = default("^.^.^.addressing");
        string neighbourViewModule = default("^.^.neighbourView");
        string protocolModule = default("^.protocol");
        string carrierModule = default("^.carrier");
        string netfilterModule = default("^.^.ipv6.ipv6");
        string ipv4NetfilterModule = default("^.^.ipv4.ip");

        int priority = default(2000000);

        // the node's gate vectors towards the constellation (space-separated)
        string constellationGates = default("gslg");

        bool encapsulateIpv4 = default(false);
        int outerHopLimit = default(255);   // of the outer IPv6 header

        @display("i=block/fork");

        @signal[packetDropped](type=inet::Packet);
        @signal[headerBytes](type=long);
        @statistic[headerBytes](title="routing header bytes attached at the ingress"; source=headerBytes; record=stats; unit=B);

    gates:
        // into the node's network-layer dispatcher: datagrams fed back after
        // encapsulation or decapsulation
        output lowerOut @loose;
}
