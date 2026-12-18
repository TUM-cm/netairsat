// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IGroundLinkPolicy.h

#ifndef __NETAIRSAT_IGROUNDLINKPOLICY_H
#define __NETAIRSAT_IGROUNDLINKPOLICY_H

#include <omnetpp.h>

#include <vector>

using namespace omnetpp;

//
// A satellite a terminal can link to: above the terminal's elevation mask, as
// seen from the terminal.
//
struct GroundLinkCandidate
{
    int satellite;          // index in the network's sat[] vector
    double elevationDeg;    // above the local horizon
    double azimuthDeg;      // from north, clockwise
    double rangeKm;         // slant range
    int link;               // the terminal's link it is on, -1: not linked

    bool isLinked() const { return link >= 0; }
};

//
// The state of one of the terminal's links (one per GSL interface).
//
struct GroundLinkState
{
    int satellite;          // the linked satellite, -1: none
    simtime_t since;        // when the link was made (valid with a satellite)
    simtime_t nextDecision; // when it is due for a decision (scheduled)
};

// why the policy is asked
enum class GroundLinkReason
{
    START,              // the first decision, for all links, at t = 0
    SCHEDULED,          // the link's decision time has come
    LOST_VISIBILITY     // the link's satellite dropped below the elevation mask
};

struct GroundLinkContext
{
    simtime_t now;
    GroundLinkReason reason;
    int link;                               // the link the decision is for, -1: all (START)
    std::vector<GroundLinkState> links;     // every link of the terminal
};

// a satellite value of GroundLinkAssignment: leave the link as it is
static const int GROUND_LINK_KEEP = -2;

struct GroundLinkAssignment
{
    int satellite = GROUND_LINK_KEEP;   // the satellite to link to, -1: no link,
                                        // GROUND_LINK_KEEP: leave the link (and its schedule) as it is
    simtime_t nextDecision;             // when to decide again for this link (in the
                                        // future; ignored with GROUND_LINK_KEEP)
};

struct GroundLinkDecision
{
    std::vector<GroundLinkAssignment> links;    // one per link of the terminal
};

//
// The decision part of a terminal's ground-satellite links, the C++ interface
// of the NED module interface IGroundLinkPolicy: which satellites a terminal
// links to, and when it decides again, per link. A terminal has one or more
// links (its GSL interfaces); every link has its own schedule.
//
// The policy is asked for all links at the start, then for one link at a time
// (context.link): when that link's decision time has come, or when its
// satellite sets. It returns an assignment for every link; the link the
// decision is for must get one (not GROUND_LINK_KEEP), the others may be kept
// or changed as well. A link keeps running when it gets its current satellite
// again (only its next decision time changes).
//
// Rules, checked by the controller: chosen satellites must be candidates, and
// a satellite can be on at most one link of the terminal.
//
// The policy returns the time of the next decision itself, so static
// durations (now + holdTime) and dynamic ones (e.g. until the satellite is
// about to set) fit the same interface.
//
class IGroundLinkPolicy
{
  public:
    virtual ~IGroundLinkPolicy() {}

    virtual GroundLinkDecision decide(
        const GroundLinkContext& context,
        const std::vector<GroundLinkCandidate>& candidates) = 0;
};

#endif
