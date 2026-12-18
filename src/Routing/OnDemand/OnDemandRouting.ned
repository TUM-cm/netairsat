//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.OnDemand;

import netairsat.Routing.IControlPlane;

//
// A control plane for source routing at scale (docs/design.md,
// table-based routing): no routes are installed, the paths are computed when an
// ingress asks for one (OnDemandPathService). Its submodule is named
// controller like CentralRouting's, so SourceRouting.routingPathsModule and
// Measurement.routingModule keep their defaults:
//
//   *.routing.typename = "netairsat.Routing.OnDemand.OnDemandRouting"
//
module OnDemandRouting like IControlPlane
{
    parameters:
        @display("i=block/network");

    submodules:
        controller: OnDemandPathService {
            @display("p=100,100");
        }
}
