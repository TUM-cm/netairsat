// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// LinkStateTypes.h

#ifndef __NETAIRSAT_LINKSTATETYPES_H
#define __NETAIRSAT_LINKSTATETYPES_H

#include <omnetpp.h>

#include <string>

#include "inet/common/geometry/common/Coord.h"
#include "inet/mobility/contract/IMobility.h"
#include "inet/networklayer/contract/IInterfaceTable.h"

using namespace omnetpp;

//
// The types shared by the link state layer of the routing (docs/design.md,
// link state): the providers report links, the LinkStateService turns them
// into the global view and the per-node neighbour views.
//

enum class NodeRole
{
    SATELLITE,
    GROUND_STATION,
    AIRCRAFT,
    USER_SATELLITE      // a terminal in orbit, not part of the shell
};

enum class LinkKind
{
    ISL_INTRA,      // within an orbit (forward / backward gates 0/1)
    ISL_INTER,      // to the next / previous orbit row (gates 2/3)
    ISL_PATCH,      // within an orbit, bridging a run of empty slots
    GSL             // ground-satellite link
};

inline const char *linkKindName(LinkKind kind)
{
    switch (kind)
    {
        case LinkKind::ISL_INTRA: return "intra_orbit";
        case LinkKind::ISL_INTER: return "inter_orbit";
        case LinkKind::ISL_PATCH: return "patch";
        case LinkKind::GSL: return "gsl";
    }
    return "?";
}

inline const char *nodeRoleName(NodeRole role)
{
    switch (role)
    {
        case NodeRole::SATELLITE: return "satellite";
        case NodeRole::GROUND_STATION: return "groundStation";
        case NodeRole::AIRCRAFT: return "aircraft";
        case NodeRole::USER_SATELLITE: return "userSatellite";
    }
    return "?";
}

// a link as a provider reports it: the two nodes and each one's output gate
// (the node's own gate, e.g. pppg$o[1] or gslg$o[0])
struct ProvidedLink
{
    LinkKind kind;
    cModule *a = nullptr;
    cGate *aOut = nullptr;
    cModule *b = nullptr;
    cGate *bOut = nullptr;
    bool enabled = true;        // usable for traffic now
    // about to be switched, traffic should leave it: the routing leaves such
    // links out; no provider sets it
    bool draining = false;
};

// the shell, from the grid file of the generated config
struct ShellInfo
{
    int orbits = 0;             // orbit rows of the grid (including missing orbits)
    int slots = 0;              // slots per orbit
    double altitudeKm = 0;
    double inclinationDeg = 0;
};

// a network node: a satellite or a terminal (ground station, aircraft)
struct NodeInfo
{
    int index = -1;             // in the global view: satellites first, then terminals by terminalIndex
    NodeRole role = NodeRole::SATELLITE;
    int roleIndex = -1;         // satellites: index in sat[]; terminals: terminalIndex
    cModule *module = nullptr;
    inet::IMobility *mobility = nullptr;
    inet::IInterfaceTable *interfaces = nullptr;

    // satellites: the grid position (-1: not in the grid)
    int orbit = -1;
    int slot = -1;

    // terminals
    std::string mode;           // "endpoint" or "router"
    std::string prefixes;       // the prefixes the terminal owns (as configured)
    double minElevationDeg = -1;    // the elevation mask of its ground links

    bool isSatellite() const { return role == NodeRole::SATELLITE; }
    bool isTerminal() const { return role != NodeRole::SATELLITE; }
};

// a link in the global view
struct LinkInfo
{
    int id = -1;
    LinkKind kind = LinkKind::GSL;
    int a = -1;                 // node indices
    int b = -1;
    cGate *aOut = nullptr;      // the nodes' output gates
    cGate *bOut = nullptr;
    int aInterfaceId = -1;      // the interfaces behind those gates
    int bInterfaceId = -1;
    bool enabled = true;
    bool draining = false;

    int other(int node) const { return node == a ? b : a; }
    int interfaceAt(int node) const { return node == a ? aInterfaceId : bInterfaceId; }
    cGate *outGateAt(int node) const { return node == a ? aOut : bOut; }
};

// a neighbour of a node, as its neighbour view sees it now
struct Neighbour
{
    int node = -1;              // index in the global view
    NodeRole role = NodeRole::SATELLITE;
    int linkId = -1;
    LinkKind kind = LinkKind::GSL;
    int interfaceId = -1;       // this node's interface towards the neighbour
    inet::Coord position;       // the neighbour's
    inet::Coord velocity;
    double lengthM = 0;         // of the link
    bool up = true;             // enabled
    bool draining = false;

    // terminal neighbours (GSL)
    int terminalIndex = -1;
    std::string mode;
    std::string prefixes;
};

#endif
