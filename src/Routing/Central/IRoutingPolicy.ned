//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// The route computation of the central control plane (see IRoutingPolicy.h):
// replaceable by its typename in the ini, e.g.
//
//   *.routing.policy.typename = "MinHopPolicy"
//
moduleinterface IRoutingPolicy
{
    @display("i=block/cogwheel");
}
