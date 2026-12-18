//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// Delay-shortest paths: the weight of a link is its propagation delay (length
// / c) at the time of the computation, as in the constellation routing of
// M. Handley, "Delay is Not an Option: Low Latency Routing in Space", HotNets
// '18 (https://doi.org/10.1145/3286062.3286075), and of Hypatia: S. Kassing
// et al., "Exploring the 'Internet from space' with Hypatia", IMC '20
// (https://doi.org/10.1145/3419394.3423635); see docs/design.md. The default policy
// of CentralRouting.
//
simple ShortestDelayPolicy like IRoutingPolicy
{
    parameters:
        // added to every link, e.g. to model a processing delay per hop
        double perHopDelay @unit(s) = default(0s);

        @display("i=block/cogwheel");
}
