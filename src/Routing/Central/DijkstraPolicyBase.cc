// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "DijkstraPolicyBase.h"

#include <functional>
#include <limits>
#include <queue>
#include <utility>

NextHops DijkstraPolicyBase::compute(const RoutingGraph& graph)
{
    const double infinity = std::numeric_limits<double>::infinity();
    const size_t numDestinations = graph.destinations.size();

    NextHops result;
    result.edge.assign(graph.numNodes, std::vector<int>(numDestinations, -1));
    result.cost.assign(graph.numNodes, std::vector<double>(numDestinations, infinity));

    std::vector<double> distance(graph.numNodes);

    typedef std::pair<double, int> Entry;

    for (size_t k = 0; k < numDestinations; k++)
    {
        int destination = graph.destinations[k];

        std::fill(distance.begin(), distance.end(), infinity);
        distance[destination] = 0;
        result.cost[destination][k] = 0;

        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
        queue.push(Entry(0, destination));

        while (!queue.empty())
        {
            Entry top = queue.top();
            queue.pop();

            int u = top.second;

            if (top.first > distance[u])
                continue;

            // a path to the destination may pass through u only if u relays
            if (u != destination && !graph.transit[u])
                continue;

            for (const RoutingEdge& edge : graph.out[u])
            {
                // the path from v goes v -> u: the opposite edge of u -> v
                int v = edge.to;
                const RoutingEdge& towards = graph.out[v][edge.reverse];
                double candidate = distance[u] + weight(towards);

                if (candidate < distance[v])
                {
                    distance[v] = candidate;
                    result.edge[v][k] = edge.reverse;
                    result.cost[v][k] = candidate;
                    queue.push(Entry(candidate, v));
                }
            }
        }
    }

    return result;
}

void DijkstraPolicyBase::handleMessage(cMessage *msg)
{
    throw cRuntimeError("A routing policy receives no messages");
}
