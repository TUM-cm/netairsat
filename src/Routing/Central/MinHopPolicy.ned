//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// Paths with the fewest hops; among those, the one with the shortest delay.
//
simple MinHopPolicy like IRoutingPolicy
{
    parameters:
        @display("i=block/cogwheel");
}
