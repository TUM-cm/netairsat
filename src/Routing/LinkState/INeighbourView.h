// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// INeighbourView.h

#ifndef __NETAIRSAT_INEIGHBOURVIEW_H
#define __NETAIRSAT_INEIGHBOURVIEW_H

#include <vector>

#include "LinkStateTypes.h"

//
// What one node knows locally (docs/design.md, architecture): its
// own position and interfaces, its current neighbours, and the occupancy of
// its own output queues. The only topology knowledge a satellite's forwarding
// protocol gets. Implementations are submodules of the node (neighbourView,
// like INeighbourView): OracleNeighbourView (exact and instantaneous), later
// one based on beacons.
//
class INeighbourView
{
  public:
    virtual ~INeighbourView() {}

    // this node
    virtual const NodeInfo& getSelf() const = 0;
    virtual inet::Coord getPosition() const = 0;
    virtual inet::Coord getVelocity() const = 0;

    // the current neighbours over the node's links, enabled or not (see
    // Neighbour::up), with their positions now
    virtual std::vector<Neighbour> getNeighbours() const = 0;

    // packets waiting in the output queue of one of this node's interfaces
    // (-1: no such interface or no queue)
    virtual int getQueueLength(int interfaceId) const = 0;
};

#endif
