// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "StaticHoldPolicy.h"

#include <algorithm>

//
// Ranks the candidates by elevation, highest first: the terminal links to the
// K highest satellites (see StaticHoldPolicy).
//
class MaxElevationPolicy : public StaticHoldPolicy
{
  protected:
    virtual std::vector<int> rank(
        const GroundLinkContext& context,
        const std::vector<GroundLinkCandidate>& candidates) override
    {
        std::vector<GroundLinkCandidate> sorted = candidates;

        std::stable_sort(sorted.begin(), sorted.end(),
            [](const GroundLinkCandidate& a, const GroundLinkCandidate& b) {
                return a.elevationDeg > b.elevationDeg;
            });

        std::vector<int> ranking;

        for (const auto& candidate : sorted)
            ranking.push_back(candidate.satellite);

        return ranking;
    }
};

Define_Module(MaxElevationPolicy);
