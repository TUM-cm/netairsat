//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.mobility.single.SatelliteMobility;

//
// A satellite outside the simulated shell (an Earth observation satellite, a
// space station, ...) that uses the shell as a relay, like a customer
// satellite linked into Starlink's laser mesh: a router with its payload and
// on-board network behind it, and one ground-satellite link (GSL) to one
// satellite of the shell at a time (see SatelliteTerminal). For a user
// satellite the "GSL" is a space-to-space link; it keeps the name and the
// mechanism of the other terminals.
//
// It flies with INET's SatelliteMobility (SGP4), like the shell's satellites,
// from a TLE set in the ini: mobility.tleData and mobility.satelliteIndex (the
// entry of the file). It is not in sat[]: not part of the grid, no ISLs, and
// the routing treats it as a terminal.
//
// Visibility: a satellite of the shell can be above, below or beside it, so
// its GroundLink sets no elevation mask; instead the satellites must be within
// the range of its terminal and the line to them must clear the atmosphere
// (see GroundLinkController; 100 km, as for the ISLs and in the
// irregular-constellations tool). The nearest satellite has the lowest delay, and
// the elevation means little here: NearestSatellitePolicy by default.
//
module UserSatellite extends SatelliteTerminal
{
    parameters:
        @display("i=misc/satellite2,#8000ff,60;is=s");
        terminalKind = "userSatellite";
        mobility.typename = default("SatelliteMobility");

        groundLink.policy.typename = default("NearestSatellitePolicy");
        groundLink.controller.minElevation = default(-90deg);
        groundLink.controller.maxRange = default(5000km);
        groundLink.controller.atmosphereAltitude = default(100km);
}
