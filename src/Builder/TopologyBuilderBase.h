// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// TopologyBuilderBase.h

#ifndef __NETAIRSAT_TOPOLOGYBUILDERBASE_H
#define __NETAIRSAT_TOPOLOGYBUILDERBASE_H

#include <omnetpp.h>

#include <vector>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "inet/common/geometry/common/Coord.h"
#include "inet/mobility/contract/IMobility.h"

#include "../Common/MapSeam.h"
#include "../Routing/LinkState/ILinkStateProvider.h"

using namespace omnetpp;

//
// Common machinery of the ISL topology builders (GridTopologyImporter):
// discovery of the satellite modules, reading their state from the mobility
// submodules, wiring the satellites' PPP interfaces with datarate channels,
// maintaining the links over time (delay updates and enable/disable by length
// and atmosphere), and dumping the resulting graph in NetworkX's node-link
// JSON format.
//
// The ISLs connect the satellites' PPP interfaces (INET's Router creates one
// PPP interface ppp[i] per pppg[i] gate, the Satellite module has 4; the
// ground links use interfaces of their own, see src/Ground). They are created
// while the network is built (see GridTopologyImporter), so PPP and the
// network configurator find them in place like NED connections.
//
// Gate index convention on the pppg[4] gate vector:
//   0/1  forward/backward (intra-orbit, also links bridging holes in an orbit)
//   2/3  left/right (inter-orbit)
//
// As an ILinkStateProvider it reports its ISLs to the routing's link state
// layer (LinkStateService), and emits islStateChanged (the number of channels
// that flipped) whenever maintainTopology() enables or disables links.
//
class TopologyBuilderBase : public cSimpleModule, public ILinkStateProvider
{
  public:
    // ILinkStateProvider: every wired ISL once, enabled if both directions are
    virtual void collectLinks(std::vector<ProvidedLink>& links) const override;

  protected:

    struct SatelliteData
    {
        int index;

        cModule *module;

        inet::Coord position;
        inet::Coord velocity;

        int plane = -1;
        int slot = -1;

        double phase = 0.0;
        double raan = -1;
        double altitude = 0.0;

        std::map<int, cDatarateChannel *> channels;
    };

    struct NeighborInfo
    {
        int forward = -1;
        int backward = -1;
        int left = -1;
        int right = -1;
    };

    const double C = 299792458.0;

    bool addIntraLinks;
    bool addInterLinks;

    int minIslLength;
    int maxIslLength;

    // links whose chord passes below Earth radius + this altitude are not
    // realizable (cut through the atmosphere); negative: no check
    double atmosphereAltitude = -1;

    // datarate of the ISL channels in bps (the builders' islDatarate)
    double islDatarate = 10e9;

    // links drawn across the whole map (their path crosses the map's west
    // edge) are styled faint, see MapSeam.h
    double mapWestEdge = -180.0;
    mapseam::FaintStyle seamStyle;

    std::vector<SatelliteData> satellites;
    std::vector<NeighborInfo> topology;

    // links (lower, higher satellite index) that bridge holes within an orbit;
    // they use the intra-orbit gates, the dump reports them as "patch"
    std::set<std::pair<int,int>> patchLinks;

    cMessage *updateTimer = nullptr;

    virtual void discoverSatellites();
    virtual void readCurrentState();

    // the satellite record of a sat[] module, nullptr if it is not one of ours
    SatelliteData *findSatellite(cModule *module);

    // connects isl gate aGate of a with bGate of b by a channel in each
    // direction; returns the a -> b channel
    cDatarateChannel *connectSatellitePair(
        cModule *a,
        int aGate,
        cModule *b,
        int bGate);

    // crossesSeam: the link is drawn across the whole map (faint style)
    void setChannelStyle(
        cDatarateChannel *ch,
        int gate,
        bool enabled,
        bool crossesSeam);

    void maintainTopology();

    // whether the chord between the two satellites stays above the
    // atmosphere (always true when atmosphereAltitude is negative)
    bool linkIsRealizable(const SatelliteData& a, const SatelliteData& b) const;

    void dumpTopology(const char *fileName);

    // creates the directory a dump file is going to be written into
    static void createParentDirectory(const char *fileName);
};

#endif
