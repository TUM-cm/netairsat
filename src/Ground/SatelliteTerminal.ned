//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// What every node that links to the satellites of the shell has in common
// (ground stations, aircraft, user satellites): a router (devices can sit behind it) with
// ground-satellite link (GSL) interfaces gsl[i], one per simultaneous link
// (numGroundLinks, 1 by default), and the GroundLink that connects each of
// them to a satellite (controller + replaceable policy, a schedule per link).
// The derived types only add their mobility.
//
// terminalIndex is the terminal's GSL gate on every satellite: unique across
// all terminals of the network (ground stations first, then aircraft, then
// user satellites), set by the network. Every satellite has one GSL gate per terminal, so any number of
// terminals can link to the same satellite.
//
// For the routing (docs/design.md, terminal roles): the kind of
// terminal (set by the derived types), its mode, endpoint or router-like, and
// the prefixes it owns.
//
// Not placed in a network itself: use GroundStation, Aircraft or UserSatellite.
//
module SatelliteTerminal extends GslRouter
{
    parameters:
        // simultaneous links to different satellites, e.g. a gateway with
        // several dishes (the satellites need no more gates for it: a terminal
        // never links twice to the same satellite)
        numGroundLinks = default(1);
        int terminalIndex;

        // "groundStation", "aircraft" or "userSatellite", set by the derived types
        string terminalKind;

        // "endpoint": originates and receives traffic for its prefixes only;
        // "router": also relays other terminals' traffic between its GSLs
        // (ground relays, after Handley, HotNets '19, and Hauri et al.,
        // HotNets '20; see docs/design.md, terminal roles)
        string mode = default("endpoint");

        // the prefixes the terminal owns, IPv4 (e.g. "100.64.3.0/24") and IPv6
        // (e.g. "fd00:0:3::/48"), space-separated; empty: the address plan's
        // default for its terminalIndex (AddressPlan)
        string prefixes = default("");
        string prefixes6 = default("");

        // what the terminal knows of its neighbours, for the routing
        neighbourView.typename = default("netairsat.Routing.LinkState.OracleNeighbourView");

    submodules:
        groundLink: GroundLink {
            @display("p=100,100");
        }
}
