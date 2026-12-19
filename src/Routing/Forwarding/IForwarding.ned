//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// The per-packet forwarding of a node (docs/design.md, per-packet routing):
// the optional submodule forwarder of every satellite and terminal
// (GslRouter), absent unless configured. Forwarding is the implementation.
//
moduleinterface IForwarding
{
    parameters:
        @display("i=block/fork");

    gates:
        output lowerOut @loose;     // to the node's network-layer dispatcher (nl)
}

//
// A per-packet forwarding protocol's decisions (IForwardingProtocol.h), the
// submodule protocol of Forwarding: SourceRouting or DraRouting.
//
moduleinterface IForwardingProtocol
{
    @display("i=block/routing");
}

//
// The encoding of a protocol's routing header (IHeaderCarrier.h), the
// submodule carrier of Forwarding: Ipv6RoutingHeaderCarrier.
//
moduleinterface IHeaderCarrier
{
    @display("i=block/encrypt");
}
