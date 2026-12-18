// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IRoutingPaths.h

#ifndef __NETAIRSAT_IROUTINGPATHS_H
#define __NETAIRSAT_IROUTINGPATHS_H

#include <vector>

//
// What a control plane intends: the path from a node to a terminal by its
// current routes, for the measurements (docs/design.md, measurement)
// to compare the packets' actual paths with. Implemented by the central
// controller (CentralRoutingController).
//
class IRoutingPaths
{
  public:
    virtual ~IRoutingPaths() {}

    // the path from node `source` to terminal node `destination` (node
    // indices of the link state view, both ends included) and its propagation
    // delay, by the last computation; false if there is none
    virtual bool getPath(int source, int destination, std::vector<int>& path, double& delay) const = 0;
};

#endif
