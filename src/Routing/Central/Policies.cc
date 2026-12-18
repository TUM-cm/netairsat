// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "DijkstraPolicyBase.h"

static const double SPEED_OF_LIGHT_M_S = 299792458.0;

//
// Delay-shortest paths, see ShortestDelayPolicy.ned.
//
class ShortestDelayPolicy : public DijkstraPolicyBase
{
  protected:
    double perHopDelay = 0;

    virtual void initialize() override
    {
        perHopDelay = par("perHopDelay").doubleValue();
    }

    virtual double weight(const RoutingEdge& edge) const override
    {
        return edge.lengthM / SPEED_OF_LIGHT_M_S + perHopDelay;
    }
};

Define_Module(ShortestDelayPolicy);

//
// Fewest hops, ties broken by delay, see MinHopPolicy.ned. A hop weighs 1, its
// delay adds less than 1e-3 (a link's delay is below 0.1 s), so no number of
// hops below 1,000 lets the delay outweigh a hop.
//
class MinHopPolicy : public DijkstraPolicyBase
{
  protected:
    virtual double weight(const RoutingEdge& edge) const override
    {
        return 1.0 + 1e-2 * (edge.lengthM / SPEED_OF_LIGHT_M_S);
    }
};

Define_Module(MinHopPolicy);
