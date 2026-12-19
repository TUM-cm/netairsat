//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.OnDemand;

//
// The path service of OnDemandRouting (IRoutingPaths), for SourceRouting's
// ingress and the measurement's intended paths, without installing routes
// (docs/design.md, table-based routing). The central controller computes and
// stores next hops for every node and terminal at every change, nodes x
// terminals (tens of millions with thousands of terminals); this one
// computes only what is asked for:
//  - the graph: the link state view's enabled, not draining links, built
//    again when the view changes (its version) or is older than
//    refreshInterval (the lengths follow the nodes);
//  - per destination asked for, one run of Dijkstra's algorithm from it over
//    the graph (E. W. Dijkstra, "A note on two problems in connexion with
//    graphs", Numerische Mathematik 1, 1959,
//    https://doi.org/10.1007/BF01386390), as the central policies: a path
//    passes only through satellites and terminals in mode "router"; it
//    gives every source's path to that destination, kept until the graph is
//    built again;
//  - the metric: "delay" (length / c + perHopDelay, ShortestDelayPolicy) or
//    "hops" (fewest hops, ties by delay, MinHopPolicy).
// Records the paths asked for and not found, the graphs built, the trees
// computed and their wall-clock time (scalars).
//
simple OnDemandPathService
{
    parameters:
        string linkStateModule = default("^.^.linkState");

        string metric @enum("delay","hops") = default("delay");
        double perHopDelay @unit(s) = default(0s);     // metric "delay"

        // the graph is built again at least this often (0: on link changes
        // only), as CentralRoutingController.recomputeInterval
        double refreshInterval @unit(s) = default(1s);

        @display("i=block/control");
}
