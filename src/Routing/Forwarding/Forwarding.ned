//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// The forwarding framework of one node (docs/design.md, per-packet routing),
// configured for all nodes at once, e.g.
//
//   **.forwarder.typename = "Forwarding"
//   **.forwarder.protocol.typename = "SourceRouting"
//
// Mechanism and decisions are separate submodules:
//  - hook: registers with the node's Ipv6, finds each packet's stage at this
//    node (ingress, transit, egress), asks the protocol and carries out its
//    decision (see ForwardingHook);
//  - protocol: the decisions (IForwardingProtocol), e.g. SourceRouting;
//  - carrier: where the protocol's routing header goes (IHeaderCarrier),
//    by default an IPv6 routing extension header.
//
// IPv4 follows the routing tables, except a site's IPv4 traffic with
// **.forwarder.hook.encapsulateIpv4 = true: IPv4 in IPv6 between the
// terminals, so the protocol routes it too (see ForwardingHook).
//
module Forwarding like IForwarding
{
    parameters:
        @display("i=block/fork");

    gates:
        output lowerOut @loose;     // to the node's network-layer dispatcher (nl)

    submodules:
        hook: ForwardingHook {
            @display("p=100,100");
        }
        protocol: <> like IForwardingProtocol {
            @display("p=250,100");
        }
        carrier: <default("Ipv6RoutingHeaderCarrier")> like IHeaderCarrier {
            @display("p=400,100");
        }

    connections:
        hook.lowerOut --> lowerOut;
}
