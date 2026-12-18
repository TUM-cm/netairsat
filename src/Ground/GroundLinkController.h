// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// GroundLinkController.h

#ifndef __NETAIRSAT_GROUNDLINKCONTROLLER_H
#define __NETAIRSAT_GROUNDLINKCONTROLLER_H

#include <omnetpp.h>

#include <string>
#include <vector>

#include "inet/common/geometry/common/Coord.h"
#include "inet/mobility/contract/IMobility.h"

#include "IGroundLinkPolicy.h"
#include "../Common/MapSeam.h"
#include "../Routing/LinkState/ILinkStateProvider.h"

using namespace omnetpp;

//
// Connects the terminal's GSL interfaces to the satellites the policy picks,
// one link per interface, each with its own schedule, see
// GroundLinkController.ned. The far ends and their gates are parameters
// (targets, gateName, farGate); below, "satellite" stands for any far end.
//
// As an ILinkStateProvider it reports its active links to the routing's link
// state layer (LinkStateService); linkChanged announces every change.
//
class GroundLinkController : public cSimpleModule, public ILinkStateProvider
{
  public:
    // ILinkStateProvider: the active links (always enabled while connected)
    virtual void collectLinks(std::vector<ProvidedLink>& links) const override;

  protected:

    // one link of the terminal: its interface behind gate gateName[i]
    struct Link
    {
        int satellite = -1;                         // -1: not linked
        int farGate = -1;                           // the far end's gate while linked
        simtime_t since;
        simtime_t nextDecision;
        cDatarateChannel *toSatellite = nullptr;    // owned by the gates while linked
        cDatarateChannel *fromSatellite = nullptr;
        cMessage *timer = nullptr;                  // the link's decision time
    };

    // configuration
    double minElevationDeg = 25.0;
    double maxRangeM = -1;                      // negative: no limit
    double atmosphereAltitudeM = -1;            // negative: no line-of-sight check
    double gslDatarate = 1e9;
    simtime_t updateInterval;
    std::string gateName;                       // the gate vector on both ends: gslg
    bool freeFarGate = false;                   // farGate "free": any free gate of the far end
    std::string linkColor;

    // links drawn across the whole map (their path crosses the map's west
    // edge) are styled faint, see MapSeam.h
    double mapWestEdge = -180.0;
    mapseam::FaintStyle seamStyle;

    // the terminal, the policy and the far ends (targets: the satellites)
    cModule *station = nullptr;
    int terminalIndex = -1;                     // the terminal's GSL gate on every satellite
    inet::IMobility *stationMobility = nullptr;
    IGroundLinkPolicy *policy = nullptr;
    std::vector<cModule *> satellites;
    std::vector<inet::IMobility *> satelliteMobilities;

    // the terminal's local frame at the time of a computation
    inet::Coord origin;
    inet::Coord up;
    inet::Coord east;
    inet::Coord north;

    // the links
    std::vector<Link> links;

    // timers and state
    cMessage *startTimer = nullptr;
    cMessage *updateTimer = nullptr;
    simtime_t unlinkedSince;                    // valid while no link is active
    simtime_t timeWithoutLink;

    simsignal_t linkChangedSignal;
    simsignal_t linkDurationSignal;
    simsignal_t linkElevationSignal;
    simsignal_t linkRangeSignal;
    simsignal_t activeLinksSignal;
    simsignal_t gslDelaySignal;

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

  public:
    virtual ~GroundLinkController();

  protected:
    void updateStationFrame();
    void lookAngles(const inet::Coord& satellite, double& elevationDeg, double& azimuthDeg, double& rangeM) const;

    // the look angles of satellite i, and why it is not visible (below the
    // elevation mask, out of range, Earth in the way), nullptr if it is
    const char *whyNotVisible(int satellite, double& elevationDeg, double& azimuthDeg, double& rangeM) const;

    // the far end's gate for a new link to satellite i: the terminal's own
    // (terminalIndex), or its lowest free one (-1: none free)
    int farGateFor(int satellite) const;

    std::vector<GroundLinkCandidate> visibleSatellites();

    // asks the policy for one link (link >= 0) or all of them (-1) and applies its decision
    void decide(GroundLinkReason reason, int link);
    void validate(const GroundLinkDecision& decision, int link, const std::vector<GroundLinkCandidate>& candidates) const;

    // checks visibility and updates the delays of the active links
    void update();

    int numActiveLinks() const;
    void linkCountChanged(int before);

    void connectLink(int link, int satellite, double rangeM);
    void disconnectLink(int link);
    void setDelays(int link, double rangeM);

    // the link's style: faint when it is drawn across the whole map
    void styleLink(int link);
};

#endif
