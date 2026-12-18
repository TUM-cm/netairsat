// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// StaticHoldPolicy.h

#ifndef __NETAIRSAT_STATICHOLDPOLICY_H
#define __NETAIRSAT_STATICHOLDPOLICY_H

#include "IGroundLinkPolicy.h"

//
// Base of the policies that keep the terminal linked to the K best satellites
// by some ranking (K: the terminal's number of links), each link held for a
// fixed time (static duration): holdTime after a decision with a satellite,
// retryInterval after one without.
//
// At the start every link gets one of the K best. When a link is due (its time
// has come, or its satellite set), only that link is decided: it keeps its
// satellite if that is still among the K best, otherwise it takes the best
// ranked satellite that no other link uses. The other links are kept.
//
// A derived policy only defines the ranking (rank()); policies with another
// strategy override decide() or implement IGroundLinkPolicy directly.
//
class StaticHoldPolicy : public cSimpleModule, public IGroundLinkPolicy
{
  protected:
    simtime_t holdTime;
    simtime_t retryInterval;

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;

    // the candidates' satellites, best first
    virtual std::vector<int> rank(
        const GroundLinkContext& context,
        const std::vector<GroundLinkCandidate>& candidates) = 0;

  public:
    virtual GroundLinkDecision decide(
        const GroundLinkContext& context,
        const std::vector<GroundLinkCandidate>& candidates) override;
};

#endif
