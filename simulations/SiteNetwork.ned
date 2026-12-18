//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.simulations;

import inet.node.ethernet.Eth1G;
import inet.node.inet.StandardHost;

//
// A constellation shell with sites behind two ground stations
// (docs/design.md, coexistence with INET): plain INET StandardHosts on the stations'
// Ethernet ports, two behind Munich (gs[2], prefix 100.64.2.0/24) and one
// behind Frankfurt (gs[6], prefix 100.64.6.0/24). Their addresses and routes
// come from INET's network configurator (sites.xml), their applications are
// INET's own; nothing of NetAirSat runs inside a site. Used by the config
// Sites (experiments.ini), which also gives the stations their Ethernet ports
// (numEthInterfaces) and the configurator its XML.
//
network SiteNetwork extends ConstellationNetwork
{
    submodules:
        munich[2]: StandardHost {
            numEthInterfaces = 1;
            @display("i=device/pc;is=s");
        }
        frankfurt: StandardHost {
            numEthInterfaces = 1;
            @display("i=device/pc;is=s");
        }

    connections allowunconnected:
        munich[0].ethg[0] <--> Eth1G <--> gs[2].ethg[0];
        munich[1].ethg[0] <--> Eth1G <--> gs[2].ethg[1];
        frankfurt.ethg[0] <--> Eth1G <--> gs[6].ethg[0];
}
