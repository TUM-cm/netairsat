//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// The mechanism of a terminal's ground-satellite links (GSLs), the same for
// every policy. A terminal has one link per GSL interface (its gslg gates,
// numGroundLinks of the SatelliteTerminal), each with its own schedule:
//  - lists the satellites above the elevation mask (candidates), with their
//    elevation, azimuth and slant range from the terminal, and the link each
//    one is on;
//  - asks the policy for all links at t = 0, then for one link at a time: when
//    the time the policy gave that link has come, or early when the link's
//    satellite sets;
//  - applies the decision per link: a link that changes satellite is
//    disconnected and connected to the new one (a datarate channel each way,
//    delay = distance / c), at runtime; links that keep their satellite stay
//    up untouched (a handover on one link does not interrupt the others);
//  - keeps the delays of the active links up to date, and records statistics.
//
// Elevations use the geocentric vertical, which differs from the geodetic one
// by at most 0.2 degrees.
//
// A satellite is visible (a candidate, and a link to it is kept) when it is
// above the elevation mask, within maxRange, and the line to it clears the
// Earth's atmosphere; the last two are off by default (ground stations,
// aircraft) and on for user satellites, which set no elevation mask instead
// (see UserSatellite.ned).
//
// The far ends and their gates are parameters (targets, gateName, farGate):
// by default the network's satellites sat[] over the gslg gates, the
// terminal's own gate on each; with farGate "free" the lowest gate of the far
// end not connected now, which the terminals share, and a far end without a
// free gate is no candidate. "Satellite" in the policy interface and the
// statistics stands for any far end. The links are GSLs for the routing's
// link state layer.
//
simple GroundLinkController
{
    parameters:
        // what the terminal links to: the network's module vector (sat: the
        // shell's satellites), and the gate vector on both ends (gslg: the
        // GSLs)
        string targets = default("sat");
        string gateName = default("gslg");

        // the far end's gate: "terminalIndex", the terminal's own on every
        // satellite (one per terminal, numGroundLinks of the satellites);
        // "free", the lowest one not connected now (shared by all terminals)
        string farGate @enum("terminalIndex","free") = default("terminalIndex");

        // satellites below this elevation are not candidates, and a link whose
        // satellite sets below it is dropped (-90deg: no mask). The default
        // is Starlink's minimum elevation as Hypatia uses it: S. Kassing et
        // al., "Exploring the 'Internet from space' with Hypatia", IMC '20
        // (https://doi.org/10.1145/3419394.3423635)
        double minElevation @unit(deg) = default(25deg);

        // satellites further away are not candidates, and a link whose
        // satellite moves beyond it is dropped; negative: no limit
        double maxRange @unit(m) = default(-1m);

        // the line to a satellite must stay above the Earth's radius plus
        // this altitude, as for the ISLs; negative: no check
        double atmosphereAltitude @unit(m) = default(-1m);

        // datarate of the GSL channels; the default is an assumption, not a
        // measured value
        double gslDatarate @unit(bps) = default(1Gbps);

        // how often the current link's delay and visibility are checked
        double updateInterval @unit(s) = default(1s);

        // the terminal, and the policy module
        string stationModule = default("^.^");
        string policyModule = default("^.policy");

        // the color of the links' connections
        string linkColor = default("orange");

        // links whose path crosses the map's west edge are drawn across the
        // whole map: they get this faint style (a connection's "ls" tag:
        // color, width, style "solid", "dot" or "da"), so they don't obscure
        // the rest of the view; the edge is the map visualizer's minLongitude
        string mapModule = default("^.^.^.map");
        string seamLinkColor = default("#c8c8c8");
        int seamLinkWidth = default(2);
        string seamLinkStyle = default("da");

        @signal[linkChanged](type=long);          // a link's new satellite, -1: no satellite
        @signal[linkDuration](type=simtime_t);    // of a link that ended
        @signal[linkElevation](type=double);      // when a link was made
        @signal[linkRange](type=double);          // when a link was made
        @signal[activeLinks](type=long);          // number of links with a satellite
        @signal[gslDelay](type=simtime_t);        // of the shortest active link

        @statistic[linkChanges](title="ground link changes"; source=linkChanged; record=count);
        @statistic[activeLinks](title="active ground links"; source=activeLinks; record=vector,timeavg,max; interpolationmode=sample-hold);
        @statistic[linkDuration](title="ground link duration"; source=linkDuration; record=vector,stats; unit=s);
        @statistic[linkElevation](title="elevation when linking"; source=linkElevation; record=stats; unit=deg);
        @statistic[linkRange](title="slant range when linking"; source=linkRange; record=stats; unit=km);
        @statistic[gslDelay](title="ground link delay"; source=gslDelay; record=vector; interpolationmode=sample-hold; unit=s);

        @display("i=block/control");
}
