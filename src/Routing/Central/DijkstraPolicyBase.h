// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// DijkstraPolicyBase.h

#ifndef __NETAIRSAT_DIJKSTRAPOLICYBASE_H
#define __NETAIRSAT_DIJKSTRAPOLICYBASE_H

#include <omnetpp.h>

#include "IRoutingPolicy.h"

using namespace omnetpp;

//
// Shortest paths to every destination terminal: one run of Dijkstra's
// algorithm (E. W. Dijkstra, "A note on two problems in connexion with
// graphs", Numerische Mathematik 1, 1959,
// https://doi.org/10.1007/BF01386390) per destination over the reversed
// graph (the links are symmetric), so every node gets the first edge of its
// shortest path. A path may pass only through transit
// nodes (satellites, terminals in mode "router"). A derived policy defines
// the weight of an edge.
//
class DijkstraPolicyBase : public cSimpleModule, public IRoutingPolicy
{
  public:
    virtual NextHops compute(const RoutingGraph& graph) override;

  protected:
    virtual double weight(const RoutingEdge& edge) const = 0;
    virtual void handleMessage(cMessage *msg) override;
};

#endif
