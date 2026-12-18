//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Forwarding;

//
// Carries a protocol's routing header as an IPv6 routing extension header
// (docs/design.md, per-packet routing): INET's Ipv6RoutingHeader right after
// the base header, with the protocol's routing type, its segments as the
// address list (8 + 16 bytes per segment) and segments left. In INET 4.7 the
// extension headers are chunks of their own after the base header, chained by
// their next header fields; the carrier keeps the chain and the base header's
// payloadLength consistent (Ipv6 cuts off anything beyond payloadLength at the
// destination). Tried in probe P9: inserted, updated in transit, removed
// without loss; transit nodes never look at it.
//
simple Ipv6RoutingHeaderCarrier like IHeaderCarrier
{
    parameters:
        @display("i=block/encrypt");
}
