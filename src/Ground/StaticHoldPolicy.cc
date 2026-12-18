// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "StaticHoldPolicy.h"

#include <algorithm>
#include <set>

void StaticHoldPolicy::initialize()
{
    holdTime = par("holdTime").doubleValue();
    retryInterval = par("retryInterval").doubleValue();

    if (holdTime <= 0 || retryInterval <= 0)
        throw cRuntimeError("holdTime and retryInterval must be positive");
}

void StaticHoldPolicy::handleMessage(cMessage *msg)
{
    throw cRuntimeError("A policy does not handle messages");
}

GroundLinkDecision StaticHoldPolicy::decide(
    const GroundLinkContext& context,
    const std::vector<GroundLinkCandidate>& candidates)
{
    int numLinks = (int)context.links.size();

    std::vector<int> ranking = rank(context, candidates);

    // the K best satellites
    std::set<int> best(ranking.begin(), ranking.begin() + std::min<size_t>(numLinks, ranking.size()));

    // the links to decide: all at the start, otherwise the one that is due
    std::vector<int> due;

    if (context.link < 0)
        for (int link = 0; link < numLinks; link++)
            due.push_back(link);
    else
        due.push_back(context.link);

    // satellites taken by the links that are not decided now
    std::set<int> used;

    for (int link = 0; link < numLinks; link++)
        if (std::find(due.begin(), due.end(), link) == due.end() && context.links[link].satellite >= 0)
            used.insert(context.links[link].satellite);

    GroundLinkDecision decision;
    decision.links.resize(numLinks);    // GROUND_LINK_KEEP

    // first the due links that keep their satellite (still among the K best)
    std::vector<int> open;

    for (int link : due)
    {
        int current = context.links[link].satellite;

        if (current >= 0 && best.count(current) && !used.count(current))
        {
            decision.links[link].satellite = current;
            decision.links[link].nextDecision = context.now + holdTime;
            used.insert(current);
        }
        else
            open.push_back(link);
    }

    // then the others: the best ranked satellite no other link uses
    for (int link : open)
    {
        auto it = std::find_if(ranking.begin(), ranking.end(),
                               [&](int satellite) { return !used.count(satellite); });

        if (it != ranking.end())
        {
            decision.links[link].satellite = *it;
            decision.links[link].nextDecision = context.now + holdTime;
            used.insert(*it);
        }
        else
        {
            decision.links[link].satellite = -1;
            decision.links[link].nextDecision = context.now + retryInterval;
        }
    }

    return decision;
}
