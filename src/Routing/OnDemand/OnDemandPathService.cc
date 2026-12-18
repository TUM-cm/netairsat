// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "OnDemandPathService.h"

#include <chrono>
#include <cstring>
#include <functional>
#include <limits>
#include <queue>
#include <utility>

Define_Module(OnDemandPathService);

static const double SPEED_OF_LIGHT_M_S = 299792458.0;

void OnDemandPathService::initialize()
{
    view = dynamic_cast<IGlobalLinkView *>(findModuleByPath(par("linkStateModule").stringValue()));

    if (!view)
        throw cRuntimeError("'%s' is not a LinkStateService (linkStateModule)", par("linkStateModule").stringValue());

    minHop = !strcmp(par("metric").stringValue(), "hops");
    perHopDelay = par("perHopDelay").doubleValue();
    refreshInterval = par("refreshInterval");
}

void OnDemandPathService::handleMessage(cMessage *msg)
{
    throw cRuntimeError("OnDemandPathService receives no messages");
}

double OnDemandPathService::weight(const Edge& edge) const
{
    double delay = edge.lengthM / SPEED_OF_LIGHT_M_S;

    // as MinHopPolicy: a hop weighs 1, its delay breaks the ties
    return minHop ? 1.0 + 1e-2 * delay : delay + perHopDelay;
}

void OnDemandPathService::buildGraph() const
{
    int numNodes = view->getNumNodes();

    out.assign(numNodes, std::vector<Edge>());
    transit.assign(numNodes, false);

    for (int n = 0; n < numNodes; n++)
    {
        const NodeInfo& node = view->getNode(n);
        transit[n] = node.isSatellite() || node.mode == "router";
    }

    // as CentralRoutingController::buildGraph
    for (const LinkInfo& link : view->getLinks())
    {
        if (!link.enabled || link.draining || link.aInterfaceId < 0 || link.bInterfaceId < 0)
            continue;

        double length = view->getLength(link.id);

        out[link.a].push_back(Edge{link.b, length});
        out[link.b].push_back(Edge{link.a, length});
    }

    trees.clear();
    built = true;
    graphVersion = view->getVersion();
    graphTime = simTime();
    graphsBuilt++;
}

const std::vector<int>& OnDemandPathService::treeTo(int destination) const
{
    auto it = trees.find(destination);

    if (it != trees.end())
        return it->second;

    auto start = std::chrono::steady_clock::now();

    const double infinity = std::numeric_limits<double>::infinity();
    int numNodes = (int)out.size();
    std::vector<double> distance(numNodes, infinity);
    std::vector<int>& next = trees[destination];
    next.assign(numNodes, -1);

    typedef std::pair<double, int> Entry;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;

    distance[destination] = 0;
    queue.push(Entry(0, destination));

    // from the destination outwards (the links are symmetric): v's path goes
    // v -> u -> ... -> destination
    while (!queue.empty())
    {
        Entry top = queue.top();
        queue.pop();

        int u = top.second;

        if (top.first > distance[u])
            continue;

        // a path to the destination may pass through u only if u relays
        if (u != destination && !transit[u])
            continue;

        for (const Edge& edge : out[u])
        {
            int v = edge.to;
            double candidate = distance[u] + weight(edge);

            if (candidate < distance[v])
            {
                distance[v] = candidate;
                next[v] = u;
                queue.push(Entry(candidate, v));
            }
        }
    }

    treesComputed++;
    treeTime.collect(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

    return next;
}

bool OnDemandPathService::getPath(int source, int destination, std::vector<int>& path, double& delay) const
{
    path.clear();
    delay = 0;
    requests++;

    int numNodes = view->getNumNodes();

    if (source < 0 || destination < 0 || source >= numNodes || destination >= numNodes)
    {
        notFound++;
        return false;
    }

    if (!built || view->getVersion() != graphVersion
        || (refreshInterval > SIMTIME_ZERO && simTime() - graphTime >= refreshInterval))
        buildGraph();

    const std::vector<int>& next = treeTo(destination);
    int current = source;
    double lengthM = 0;

    path.push_back(current);

    while (current != destination && next[current] >= 0 && (int)path.size() <= numNodes)
    {
        int following = next[current];

        for (const Edge& edge : out[current])
        {
            if (edge.to == following)
            {
                lengthM += edge.lengthM;
                break;
            }
        }

        current = following;
        path.push_back(current);
    }

    if (current != destination)
    {
        path.clear();
        notFound++;
        return false;
    }

    delay = lengthM / SPEED_OF_LIGHT_M_S;
    return true;
}

void OnDemandPathService::finish()
{
    recordScalar("pathRequests", requests);
    recordScalar("pathsNotFound", notFound);
    recordScalar("graphsBuilt", graphsBuilt);
    recordScalar("treesComputed", treesComputed);

    if (treeTime.getCount() > 0)
    {
        recordScalar("treeComputationTime:mean", treeTime.getMean(), "s");
        recordScalar("treeComputationTime:max", treeTime.getMax(), "s");
    }

    EV_INFO << "On-demand paths: " << requests << " asked for, " << notFound << " not found; " << graphsBuilt
            << " graphs built, " << treesComputed << " trees computed" << endl;
}
