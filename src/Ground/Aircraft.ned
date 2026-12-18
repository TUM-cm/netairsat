//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.mobility.single.GnssTrackMobility;

//
// An aircraft with a satellite terminal (like Starlink's aviation terminals):
// a router with the passengers' devices behind it, and one ground-satellite
// link (GSL) to one satellite at a time (see SatelliteTerminal), on the ground
// at the gate as well as in flight.
//
// It flies with INET's GnssTrackMobility: a track of WGS84 waypoints
// (latitude, longitude, altitude, time) set in the ini, e.g.
// mobility.trackData = "lat,lon,alt,time\n...", interpolated along the great
// circle. With faceForward its body axis points along the direction of travel.
//
// The elevation mask of its GroundLink is measured against the local horizon,
// not against the fuselage (roll and pitch are ignored).
//
// The Ethernet ports for the devices on board are not instantiated yet
// (numEthInterfaces = 0).
//
module Aircraft extends SatelliteTerminal
{
    parameters:
        @display("i=misc/airplane;is=s");
        terminalKind = "aircraft";
        mobility.typename = default("GnssTrackMobility");
        mobility.faceForward = default(true);
}
