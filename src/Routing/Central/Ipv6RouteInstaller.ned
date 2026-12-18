//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// Installs the central route computation into the nodes' IPv6 routing tables,
// like Ipv4RouteInstaller: per node one route per IPv6 prefix of every
// reachable destination terminal, over the computed interface, no next hop
// (all links are point-to-point: INET's Ipv6 sends to the destination itself,
// without neighbour discovery), its own routes marked as its own (route
// source) and the only ones it adds, changes or deletes.
//
// Each installation is a diff against the tables' actual content, which also
// restores what INET took away: Ipv6RoutingTable deletes every route over an
// interface that loses its carrier and never restores it (probe P7c), so
// after a GSL handover or a disabled ISL the next installation finds those
// routes missing and adds them again where the computation still wants them.
// After any change or removal on a node, its destination cache is purged
// (INET purges it on an added route and on a carrier loss only; Ipv6 forwards
// by the cache before the table).
//
// Nodes without IPv6 (hasIpv6 = false) are skipped; if no node has IPv6, the
// controller's forwarding check skips this installer.
//
simple Ipv6RouteInstaller like IRouteInstaller
{
    parameters:
        int metric = default(1);

        @display("i=block/table2");
}
