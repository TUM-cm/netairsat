//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.mobility.static.StationaryMobility;

//
// A ground station, modelled after Starlink's ground segment: a router (a
// gateway, or a user terminal) at a fixed place on the Earth, with devices
// behind it, and one ground-satellite link (GSL) to one satellite at a time
// (see SatelliteTerminal).
//
// The location is set in the ini: mobility.initialLatitude, initialLongitude
// and initialAltitude.
//
// The Ethernet ports for the devices behind the station are not instantiated
// yet (numEthInterfaces = 0): set **.gs[*].numEthInterfaces to give the
// station ports.
//
module GroundStation extends SatelliteTerminal
{
    parameters:
        @display("is=s");
        terminalKind = "groundStation";
        mobility.typename = default("StationaryMobility");
}
