//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// Keeps the terminal linked to the K satellites with the shortest slant range
// (the lowest delays), K being the terminal's number of links. Each link is
// held for a fixed time (static duration); when it is due, it keeps its
// satellite if that is still among the K nearest, otherwise it takes the
// nearest one no other link uses. With no satellite left for a link it asks
// again after retryInterval. With one link it is the nearest-satellite mode
// of Hypatia's ground stations: S. Kassing et al., "Exploring the 'Internet
// from space' with Hypatia", IMC '20 (https://doi.org/10.1145/3419394.3423635).
//
simple NearestSatellitePolicy like IGroundLinkPolicy
{
    parameters:
        // how long a link is kept before the station decides again
        double holdTime @unit(s) = default(15s);

        // when to ask again with no satellite visible
        double retryInterval @unit(s) = default(1s);

        @display("i=block/cogwheel");
}
