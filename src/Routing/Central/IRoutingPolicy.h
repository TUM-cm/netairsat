// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IRoutingPolicy.h

#ifndef __NETAIRSAT_IROUTINGPOLICY_H
#define __NETAIRSAT_IROUTINGPOLICY_H

#include "RoutingGraph.h"

//
// The decision of the central control plane: which edge every node takes
// towards every destination terminal (docs/design.md, table-based routing).
// Implemented by the policy submodule of CentralRouting (like IRoutingPolicy),
// e.g. ShortestDelayPolicy or MinHopPolicy; the controller and the installers
// are the mechanism.
//
class IRoutingPolicy
{
  public:
    virtual ~IRoutingPolicy() {}

    virtual NextHops compute(const RoutingGraph& graph) = 0;
};

#endif
