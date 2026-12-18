// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IGlobalLinkView.h

#ifndef __NETAIRSAT_IGLOBALLINKVIEW_H
#define __NETAIRSAT_IGLOBALLINKVIEW_H

#include <vector>

#include "LinkStateTypes.h"

//
// The whole network as the link state layer knows it (docs/design.md,
// architecture): every node and every link, with positions taken from the
// mobility at the time of the call. For the central control plane, oracle
// services, and protocols that are global by design; a satellite's forwarding
// protocol gets an INeighbourView instead.
//
class IGlobalLinkView
{
  public:
    virtual ~IGlobalLinkView() {}

    virtual const ShellInfo& getShell() const = 0;

    // the nodes: satellites 0..getNumSatellites()-1, then the terminals in
    // the order of their terminalIndex
    virtual int getNumNodes() const = 0;
    virtual int getNumSatellites() const = 0;
    virtual const NodeInfo& getNode(int node) const = 0;

    // the node index of a network node module, -1 if it is none
    virtual int findNode(const cModule *module) const = 0;

    // the current links (enabled or not, draining or not) and those of a node
    virtual const std::vector<LinkInfo>& getLinks() const = 0;
    virtual const std::vector<int>& getLinksOf(int node) const = 0;

    // now, from the mobility
    virtual inet::Coord getPosition(int node) const = 0;
    virtual inet::Coord getVelocity(int node) const = 0;
    virtual double getLength(int link) const = 0;       // m
    virtual double getDelay(int link) const = 0;        // s, length / c

    // increases whenever the links change (for consumers caching results)
    virtual long getVersion() const = 0;
};

#endif
