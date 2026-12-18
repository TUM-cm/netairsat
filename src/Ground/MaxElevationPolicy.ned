//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// Keeps the terminal linked to the K satellites highest above the horizon (the
// shortest path through the atmosphere, the best link budget), K being the
// terminal's number of links. Each link is held for a fixed time (static
// duration); when it is due, it keeps its satellite if that is still among the
// K highest, otherwise it takes the highest one no other link uses. With no
// satellite left for a link it asks again after retryInterval.
//
simple MaxElevationPolicy like IGroundLinkPolicy
{
    parameters:
        // how long a link is kept before the station decides again
        // (Starlink reassigns its user terminals to satellites every 15 s:
        // N. Mohan et al., "A Multifaceted Look at Starlink Performance",
        // WWW '24, https://doi.org/10.1145/3589334.3645328)
        double holdTime @unit(s) = default(15s);

        // when to ask again with no satellite visible
        double retryInterval @unit(s) = default(1s);

        @display("i=block/cogwheel");
}
