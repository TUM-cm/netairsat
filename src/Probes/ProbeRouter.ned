//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Probes;

import netairsat.Ground.GslRouter;

//
// The router of the INET probe networks (docs/design.md): a
// GslRouter (PPP interfaces, GSL interfaces connected at runtime), as the
// satellites and terminals are, plus optional netfilter hooks (ProbeHook)
// that can inject packets into the node's link-layer dispatcher.
//
module ProbeRouter extends GslRouter
{
    parameters:
        int numProbeHooks = default(0);

    submodules:
        probeHook[numProbeHooks]: ProbeHook {
            @display("p=150,350,row,100");
        }

    connections:
        for i=0..numProbeHooks-1 {
            probeHook[i].lowerOut --> li.in++;
        }
}
