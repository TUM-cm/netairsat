// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// GridTopologyImporter.h

#ifndef __NETAIRSAT_GRIDTOPOLOGYIMPORTER_H
#define __NETAIRSAT_GRIDTOPOLOGYIMPORTER_H

#include "TopologyBuilderBase.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

//
// Wires the ISL topology of a generated shell, see GridTopologyImporter.ned:
// the hexGrid (naive or patched) exactly as the irregular-constellations
// tool built it, taken as data from the grid file, or our plusGrid (based on
// the +Grid of Bhattacherjee and Singla), derived from the grid positions in
// the grid file.
//
// The links are created while the network is built: ConstellationNetwork
// calls wireIsls() once its submodules exist, so the ISLs are in place like
// NED connections when PPP and the network configurator initialize. What
// needs the satellites' positions (delays, the atmosphere check, the length
// check) follows at initialization.
//
class GridTopologyImporter : public TopologyBuilderBase
{
  protected:

    // a hexGrid link of the irregular-constellations tool, from the grid file
    struct ArtifactLink
    {
        int a;
        int b;
        std::string kind;       // "intra_orbit", "inter_orbit" or "patch"
        double lengthKm;        // at the epoch, by the irregular-constellations tool
    };

    bool wired = false;                     // wireIsls() has run
    bool maintained = false;                // the first maintenance (at t = 0) has run

    int orbits = 0;                         // orbit rows of the grid
    int slots = 0;                          // slots per orbit
    std::vector<std::vector<int>> cells;    // [orbit][slot] -> satellite index, -1: hole
    std::vector<ArtifactLink> hexGridLinks;     // the naive hexGrid
    std::vector<ArtifactLink> hexGridPatches;   // the links the patched hexGrid adds
    std::set<std::pair<int,int>> createdLinks;  // (lower, higher) satellite index
    std::map<std::pair<int,int>, cDatarateChannel *> linkChannels;  // a channel of each link

    // satellites a link within an orbit may pass over when it is oriented
    // (the irregular-constellations tool's patches bridge satellites without
    // laser terminals, which have no link in its graph); empty: none
    std::vector<bool> passOver;

    bool plusGrid = false;
    bool patchHoles = false;
    bool showGridAssignment = false;

  public:
    // creates the ISLs; called by ConstellationNetwork while the network is
    // built, after the satellites exist and before initialization
    void wireIsls();

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    void readParameters();
    void readGrid();
    void readArtifactLinks(const cValueMap *grid, const char *key, std::vector<ArtifactLink>& links);

    // the hexGrid: the irregular-constellations tool's links, taken as data
    // from the grid file
    void wireHexGrid();

    // the plusGrid: ours, based on the +Grid of Bhattacherjee and Singla,
    // derived from the grid positions
    void wirePlusGrid();

    // wires one link: within an orbit (intra-orbit links and patches) on the
    // forward/backward gates 0/1, between orbits on gates 2/3 (towards the
    // next/previous orbit row)
    void wire(int a, int b, bool interOrbit, bool patch);

    // whether all slots strictly between two slots of an orbit, going forward
    // from slot `from` to slot `to`, are empty (or hold satellites in passOver)
    bool onlyHolesBetween(int orbit, int from, int to) const;

    // whether a created link's channel is currently enabled
    bool linkEnabled(const std::pair<int,int>& key) const;

    void reportLinkState();

    // compares the lengths of the irregular-constellations tool's links at
    // t = 0 with INET's
    void checkLengths();
};

#endif
