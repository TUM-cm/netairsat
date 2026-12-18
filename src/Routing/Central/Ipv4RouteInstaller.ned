//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// Installs the central route computation into the nodes' IPv4 routing tables:
// per node one route per IPv4 prefix of every reachable destination terminal,
// over the computed interface, no gateway, its own routes marked as its own
// (route source) and the only ones it adds, changes or deletes. Each
// installation is a diff against the tables' actual content.
//
simple Ipv4RouteInstaller like IRouteInstaller
{
    parameters:
        int metric = default(1);

        @display("i=block/table2");
}
