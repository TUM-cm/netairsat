// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// OracleNeighbourView.h

#ifndef __NETAIRSAT_ORACLENEIGHBOURVIEW_H
#define __NETAIRSAT_ORACLENEIGHBOURVIEW_H

#include <omnetpp.h>

#include "IGlobalLinkView.h"
#include "INeighbourView.h"

using namespace omnetpp;

//
// A node's neighbour view with exact, instantaneous knowledge, see
// OracleNeighbourView.ned.
//
class OracleNeighbourView : public cSimpleModule, public INeighbourView
{
  protected:
    IGlobalLinkView *linkState = nullptr;
    int node = -1;

  public:
    virtual const NodeInfo& getSelf() const override;
    virtual inet::Coord getPosition() const override;
    virtual inet::Coord getVelocity() const override;
    virtual std::vector<Neighbour> getNeighbours() const override;
    virtual int getQueueLength(int interfaceId) const override;

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;

    void checkReady() const;
};

#endif
