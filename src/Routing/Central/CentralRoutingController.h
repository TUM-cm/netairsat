// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// CentralRoutingController.h

#ifndef __NETAIRSAT_CENTRALROUTINGCONTROLLER_H
#define __NETAIRSAT_CENTRALROUTINGCONTROLLER_H

#include <omnetpp.h>

#include <vector>

#include "IRouteInstaller.h"
#include "IRoutingPaths.h"
#include "IRoutingPolicy.h"

using namespace omnetpp;

//
// The central control plane's mechanism, see CentralRoutingController.ned.
//
class CentralRoutingController : public cSimpleModule, public cListener, public IRoutingPaths
{
  public:
    // IRoutingPaths: by the last computation (the routes installed)
    virtual bool getPath(int source, int destination, std::vector<int>& path, double& delay) const override;

  protected:
    // per pair of terminals (source, destination): its path statistics
    struct PairStats
    {
        cOutVector *delay = nullptr;
        cOutVector *hops = nullptr;
        std::vector<int> lastPath;
        simtime_t lastRecorded = -1;
        long pathChanges = 0;
        bool reachable = false;
    };

    IGlobalLinkView *view = nullptr;
    IAddressPlan *plan = nullptr;
    IRoutingPolicy *policy = nullptr;
    std::vector<IRouteInstaller *> installers;

    RoutingGraph graph;
    NextHops hops;

    simtime_t recomputeInterval;
    simtime_t pairStatsInterval;
    bool checkForwarding = true;
    bool checkFatal = false;
    simtime_t checkInterval;
    simtime_t lastCheck = -1;
    long checks = 0;

    cMessage *recomputeTimer = nullptr;     // a recomputation at the current time
    cMessage *periodicTimer = nullptr;

    long recomputations = 0;
    long totalProblems = 0;

    std::vector<int> terminals;             // node indices, the destinations
    std::vector<int> destinationIndex;      // per node: its index in terminals, -1: none
    std::vector<PairStats> pairs;           // [source terminal * T + destination terminal]

    simsignal_t linkStateChangedSignal;
    simsignal_t recomputationTimeSignal;
    simsignal_t routesChangedSignal;
    simsignal_t reachablePairsSignal;
    simsignal_t unreachablePairsSignal;
    simsignal_t forwardingProblemsSignal;

  public:
    virtual ~CentralRoutingController();

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    using cListener::receiveSignal;
    virtual void receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details) override;

    void scheduleRecomputation();
    void recompute();
    void buildGraph();

    // follows the installed tables; returns the problems found
    long checkTables();

    void recordPairs();
};

#endif
