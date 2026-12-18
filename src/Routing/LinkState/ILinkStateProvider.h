// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ILinkStateProvider.h

#ifndef __NETAIRSAT_ILINKSTATEPROVIDER_H
#define __NETAIRSAT_ILINKSTATEPROVIDER_H

#include <vector>

#include "LinkStateTypes.h"

//
// A module that creates links and knows their state: the topology builders
// (ISLs) and the GroundLinkControllers (GSLs). The LinkStateService finds every
// module implementing it at initialization and asks it for its links whenever
// its view has to be rebuilt. A provider emits a signal when its links change
// (the builders: islStateChanged, the controllers: linkChanged); the service
// listens to both at the network module. A new kind of link (inter-shell,
// terrestrial) is a new provider, the routing does not change.
//
class ILinkStateProvider
{
  public:
    virtual ~ILinkStateProvider() {}

    // appends the provider's current links (connected ones only)
    virtual void collectLinks(std::vector<ProvidedLink>& links) const = 0;
};

#endif
