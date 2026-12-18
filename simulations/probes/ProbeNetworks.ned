//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.simulations.probes;

import inet.networklayer.configurator.ipv4.Ipv4NetworkConfigurator;
import inet.networklayer.configurator.ipv6.Ipv6FlatNetworkConfigurator;
import inet.node.ethernet.Eth100M;
import inet.node.inet.StandardHost;
import netairsat.Probes.ProbeMonitor;
import netairsat.Probes.ProbeRouter;

//
// The networks of the probes (docs/design.md, README.md in this
// folder): small hand-made networks of ProbeRouters (GslRouters, like the
// satellites and terminals) and INET hosts, instrumented by a ProbeMonitor.
// With enableIpv6 they get an IPv6 configurator as well (the nodes need
// **.hasIpv6 = true in the ini).
//

channel Fast extends ned.DatarateChannel
{
    datarate = 100Mbps;
    delay = 1ms;
}

channel Slow extends ned.DatarateChannel
{
    datarate = 5Mbps;
    delay = 5ms;
}

//
// P1, P5, P7a: hostA - r1 - r2 - hostB, the r1 - r2 link (an "ISL") is slow.
//
network ChainProbe
{
    parameters:
        bool enableIpv6 = default(false);

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=100,50");
        }
        configurator6: Ipv6FlatNetworkConfigurator if enableIpv6 {
            @display("p=250,50");
        }
        monitor: ProbeMonitor {
            @display("p=400,50");
        }
        hostA: StandardHost {
            numPppInterfaces = 1;
            @display("p=100,200");
        }
        r1: ProbeRouter {
            numPppInterfaces = 2;
            @display("p=250,200");
        }
        r2: ProbeRouter {
            numPppInterfaces = 2;
            @display("p=400,200");
        }
        hostB: StandardHost {
            numPppInterfaces = 1;
            @display("p=550,200");
        }

    connections:
        hostA.pppg[0] <--> Fast <--> r1.pppg[0];
        r1.pppg[1] <--> Slow <--> r2.pppg[0];
        r2.pppg[1] <--> Fast <--> hostB.pppg[0];
}

//
// P2, P3, P4, P7b: a "terminal" r1 (hostA behind it) with a GSL interface,
// connected at runtime to the "satellite" r2 or r3, both linked to hostB.
//
network GslProbe
{
    parameters:
        bool enableIpv6 = default(false);

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=100,50");
        }
        configurator6: Ipv6FlatNetworkConfigurator if enableIpv6 {
            @display("p=250,50");
        }
        monitor: ProbeMonitor {
            @display("p=400,50");
        }
        hostA: StandardHost {
            numPppInterfaces = 1;
            @display("p=100,250");
        }
        r1: ProbeRouter {
            numPppInterfaces = 1;
            numGroundLinks = 1;
            @display("p=250,250");
        }
        r2: ProbeRouter {
            numPppInterfaces = 1;
            numGroundLinks = 1;
            @display("p=400,180");
        }
        r3: ProbeRouter {
            numPppInterfaces = 1;
            numGroundLinks = 1;
            @display("p=400,320");
        }
        hostB: StandardHost {
            numPppInterfaces = 2;
            @display("p=550,250");
        }

    connections allowunconnected:
        hostA.pppg[0] <--> Fast <--> r1.pppg[0];
        r2.pppg[0] <--> Fast <--> hostB.pppg[0];
        r3.pppg[0] <--> Fast <--> hostB.pppg[1];
}

//
// P6: a ground station gs with a site (siteA, siteB on its two Ethernet
// ports) and a GSL interface, and two "satellites" sat1 - sat2 with an ISL;
// the GSL stays unconnected (the configurator runs before any GSL exists).
//
network SiteProbe
{
    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=100,50");
        }
        monitor: ProbeMonitor {
            @display("p=400,50");
        }
        siteA: StandardHost {
            numEthInterfaces = 1;
            @display("p=100,180");
        }
        siteB: StandardHost {
            numEthInterfaces = 1;
            @display("p=100,320");
        }
        gs: ProbeRouter {
            numEthInterfaces = 2;
            numGroundLinks = 1;
            @display("p=250,250");
        }
        sat1: ProbeRouter {
            numPppInterfaces = 1;
            numGroundLinks = 1;
            @display("p=400,250");
        }
        sat2: ProbeRouter {
            numPppInterfaces = 1;
            numGroundLinks = 1;
            @display("p=550,250");
        }

    connections allowunconnected:
        siteA.ethg[0] <--> Eth100M <--> gs.ethg[0];
        siteB.ethg[0] <--> Eth100M <--> gs.ethg[1];
        sat1.pppg[0] <--> Fast <--> sat2.pppg[0];
}

//
// P8, P9: two paths from r1 to r4, the shorter r1 - r2 - r4 and the longer
// r1 - r3 - r5 - r4, so the routing tables send hostA's packets for hostB via
// r2 and a hook can redirect them via r3.
//
network HookProbe
{
    parameters:
        bool enableIpv6 = default(false);

    submodules:
        configurator: Ipv4NetworkConfigurator {
            @display("p=100,50");
        }
        configurator6: Ipv6FlatNetworkConfigurator if enableIpv6 {
            @display("p=250,50");
        }
        monitor: ProbeMonitor {
            @display("p=400,50");
        }
        hostA: StandardHost {
            numPppInterfaces = 1;
            @display("p=50,250");
        }
        r1: ProbeRouter {
            numPppInterfaces = 3;
            @display("p=180,250");
        }
        r2: ProbeRouter {
            numPppInterfaces = 2;
            @display("p=330,150");
        }
        r3: ProbeRouter {
            numPppInterfaces = 2;
            @display("p=280,350");
        }
        r5: ProbeRouter {
            numPppInterfaces = 2;
            @display("p=400,350");
        }
        r4: ProbeRouter {
            numPppInterfaces = 3;
            @display("p=500,250");
        }
        hostB: StandardHost {
            numPppInterfaces = 1;
            @display("p=630,250");
        }

    connections:
        hostA.pppg[0] <--> Fast <--> r1.pppg[0];
        r1.pppg[1] <--> Fast <--> r2.pppg[0];
        r2.pppg[1] <--> Fast <--> r4.pppg[0];
        r1.pppg[2] <--> Fast <--> r3.pppg[0];
        r3.pppg[1] <--> Fast <--> r5.pppg[0];
        r5.pppg[1] <--> Fast <--> r4.pppg[1];
        r4.pppg[2] <--> Fast <--> hostB.pppg[0];
}
