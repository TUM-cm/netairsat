// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// OnDemandPathService.h

#ifndef __NETAIRSAT_ONDEMANDPATHSERVICE_H
#define __NETAIRSAT_ONDEMANDPATHSERVICE_H

#include <omnetpp.h>

#include <map>
#include <vector>

#include "../Central/IRoutingPaths.h"
#include "../LinkState/IGlobalLinkView.h"

using namespace omnetpp;

//
// Paths computed when asked for, see OnDemandPathService.ned.
//
class OnDemandPathService : public cSimpleModule, public IRoutingPaths
{
  public:
    // IRoutingPaths: by the current links
    virtual bool getPath(int source, int destination, std::vector<int>& path, double& delay) const override;

  protected:
    // a usable link from a node
    struct Edge
    {
        int to = -1;
        double lengthM = 0;
    };

    IGlobalLinkView *view = nullptr;
    bool minHop = false;
    double perHopDelay = 0;
    simtime_t refreshInterval;

    // the graph, built when needed (getPath is const: a cache)
    mutable bool built = false;
    mutable long graphVersion = -1;
    mutable simtime_t graphTime;
    mutable std::vector<std::vector<Edge>> out;
    mutable std::vector<bool> transit;      // may relay: satellites, terminals in mode "router"

    // per destination: each node's next node towards it (-1: none), for the
    // graph of now
    mutable std::map<int, std::vector<int>> trees;

    // statistics
    mutable long requests = 0;
    mutable long notFound = 0;
    mutable long graphsBuilt = 0;
    mutable long treesComputed = 0;
    mutable cStdDev treeTime;               // s, wall clock

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    void buildGraph() const;
    const std::vector<int>& treeTo(int destination) const;
    double weight(const Edge& edge) const;
};

#endif
