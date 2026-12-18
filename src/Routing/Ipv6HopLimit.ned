//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing;

//
// The hop limit of the IPv6 datagrams the nodes originate (docs/design.md,
// table-based routing). INET's Ipv6 has no parameter for it, unlike Ipv4's
// timeToLive: a datagram whose application asks for no hop limit gets
// IPv6_DEFAULT_ADVCURHOPLIMIT (30), too few for paths across a large shell
// (up to 90 hops on Starlink 483_43). This module registers an IPv6
// local-out hook on every network node with IPv6 and raises exactly that
// default to hopLimit; a hop limit an application or protocol set itself
// (e.g. 255 for neighbour discovery, or a traceroute's) is left alone.
//
simple Ipv6HopLimit
{
    parameters:
        int hopLimit = default(255);

        // the hooks' netfilter priority (before the measurement's)
        int hookPriority = default(0);

        @display("i=block/cogwheel");
}
