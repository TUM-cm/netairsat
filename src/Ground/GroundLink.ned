//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// The ground-satellite link management of a ground station: the controller
// (mechanism: lists the visible satellites, connects and disconnects the link,
// keeps its delay up to date) and the policy (decision: which satellite, and
// when to decide again). The policy is replaceable from the ini:
//
//   **.gs[*].groundLink.policy.typename = "NearestSatellitePolicy"
//
module GroundLink
{
    parameters:
        @display("i=block/network2");

    submodules:
        policy: <default("MaxElevationPolicy")> like IGroundLinkPolicy {
            @display("p=100,100");
        }
        controller: GroundLinkController {
            @display("p=250,100");
        }
}
