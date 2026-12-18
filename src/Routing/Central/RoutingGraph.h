// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// RoutingGraph.h

#ifndef __NETAIRSAT_ROUTINGGRAPH_H
#define __NETAIRSAT_ROUTINGGRAPH_H

#include <vector>

#include "../LinkState/LinkStateTypes.h"

//
// The input and output of the central route computation (docs/design.md,
// table-based routing): the usable links as a directed graph over the link state
// view's nodes, and per node the edge to take towards each destination
// terminal. Policies compute on it; installers turn the result into routing
// table entries of one address family.
//

// a usable link in one direction
struct RoutingEdge
{
    int from = -1;              // node indices of the link state view
    int to = -1;
    int linkId = -1;
    int reverse = -1;           // index of the opposite edge in out[to]
    int interfaceId = -1;       // the outgoing interface at `from`
    double lengthM = 0;
    double datarate = 0;        // bps, of the channel from `from`
    LinkKind kind = LinkKind::GSL;
};

struct RoutingGraph
{
    int numNodes = 0;
    int numSatellites = 0;

    // per node: whether a path may pass through it (satellites, and
    // terminals in mode "router"); any node may start a path
    std::vector<bool> transit;

    // the destination terminals (node indices)
    std::vector<int> destinations;

    // per node its outgoing edges (enabled links only, draining ones left out)
    std::vector<std::vector<RoutingEdge>> out;
};

struct NextHops
{
    // [node][k]: the index into out[node] of the edge towards destinations[k],
    // -1: no path (or node == destination)
    std::vector<std::vector<int>> edge;

    // [node][k]: the cost of the path in the policy's own measure
    std::vector<std::vector<double>> cost;
};

#endif
