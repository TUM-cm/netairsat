//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

import netairsat.Routing.IControlPlane;

//
// The central control plane (docs/design.md, table-based routing): routes to
// every terminal's prefixes, computed from the link state view and written
// into the nodes' routing tables, like INET's configurator does once, but
// again on every link change. It follows the central routing of Hypatia:
// S. Kassing et al., "Exploring the 'Internet from space' with Hypatia",
// IMC '20 (https://doi.org/10.1145/3419394.3423635). Mechanism and decision
// are separate submodules:
//  - controller: triggers, graph, installation, checks, statistics;
//  - policy: the route computation (ShortestDelayPolicy by default, or
//    MinHopPolicy, or any module like IRoutingPolicy);
//  - ipv4, ipv6: the installers of the two address families (dual stack;
//    the IPv6 one does nothing on nodes without IPv6).
//
module CentralRouting like IControlPlane
{
    parameters:
        @display("i=block/network");

    submodules:
        controller: CentralRoutingController {
            @display("p=100,100");
        }
        policy: <default("ShortestDelayPolicy")> like IRoutingPolicy {
            @display("p=250,100");
        }
        ipv4: <default("Ipv4RouteInstaller")> like IRouteInstaller {
            @display("p=400,100");
        }
        ipv6: <default("Ipv6RouteInstaller")> like IRouteInstaller {
            @display("p=550,100");
        }
}
