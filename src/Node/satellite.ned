//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Node;

import inet.mobility.single.SatelliteMobility;
import netairsat.Ground.GslRouter;

//
// A satellite: a router flown by INET's SatelliteMobility, with
//  - four PPP interfaces for its inter-satellite links (ISLs), connected by
//    the topology builder: pppg[0]/pppg[1] forward/backward within the orbit,
//    pppg[2]/pppg[3] to the next/previous orbit;
//  - one ground-satellite link interface per ground station (gsl, from
//    GslRouter), connected at runtime by the ground station that links to it.
//
module Satellite extends GslRouter
{
    parameters:
        @networkNode;
        mobility.typename = "SatelliteMobility";
        string tleName = "";
        int planeId @mutable = default(-1);
        int slotId @mutable = default(-1);

        // ISL laser terminals of this satellite: the hexGrid topology is a
        // 3-ISL pattern, the plusGrid a 4-ISL one
        int islTerminals = default(3);

        // the ISL interfaces: pppg[0..3], connected by the topology builder
        // (interfaces left unconnected have no carrier)
        numPppInterfaces = 4;

        // what the satellite knows of its neighbours, for the routing
        neighbourView.typename = default("netairsat.Routing.LinkState.OracleNeighbourView");
}
