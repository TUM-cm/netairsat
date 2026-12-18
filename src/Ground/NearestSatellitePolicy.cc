// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "StaticHoldPolicy.h"

#include <algorithm>

//
// Ranks the candidates by slant range, nearest first: the terminal links to the
// K nearest satellites (see StaticHoldPolicy).
//
class NearestSatellitePolicy : public StaticHoldPolicy
{
  protected:
    virtual std::vector<int> rank(
        const GroundLinkContext& context,
        const std::vector<GroundLinkCandidate>& candidates) override
    {
        std::vector<GroundLinkCandidate> sorted = candidates;

        std::stable_sort(sorted.begin(), sorted.end(),
            [](const GroundLinkCandidate& a, const GroundLinkCandidate& b) {
                return a.rangeKm < b.rangeKm;
            });

        std::vector<int> ranking;

        for (const auto& candidate : sorted)
            ranking.push_back(candidate.satellite);

        return ranking;
    }
};

Define_Module(NearestSatellitePolicy);
