// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// LinkStateService.h

#ifndef __NETAIRSAT_LINKSTATESERVICE_H
#define __NETAIRSAT_LINKSTATESERVICE_H

#include <omnetpp.h>

#include <unordered_map>
#include <vector>

#include "IGlobalLinkView.h"
#include "ILinkStateProvider.h"

using namespace omnetpp;

//
// The link state layer: the global view of nodes and links, rebuilt from the
// providers after changes; see LinkStateService.ned.
//
class LinkStateService : public cSimpleModule, public cListener, public IGlobalLinkView
{
  protected:
    ShellInfo shell;
    std::vector<NodeInfo> nodes;
    int numSatellites = 0;
    std::unordered_map<const cModule *, int> nodeIndex;

    std::vector<ILinkStateProvider *> providers;

    // the view, rebuilt on the first query after a change
    mutable bool valid = false;
    mutable std::vector<LinkInfo> links;
    mutable std::vector<std::vector<int>> linksOf;
    long version = 0;

    // changes are announced once per simulation time
    cMessage *notifyTimer = nullptr;
    cMessage *checkTimer = nullptr;

    bool check = true;
    bool checkFatal = false;
    long totalMismatches = 0;
    long checks = 0;

    simsignal_t islStateChangedSignal;
    simsignal_t linkChangedSignal;
    simsignal_t linkStateChangedSignal;
    simsignal_t enabledIslsSignal;
    simsignal_t disabledIslsSignal;
    simsignal_t activeGslsSignal;
    simsignal_t checkMismatchesSignal;

  public:
    virtual ~LinkStateService();

    // IGlobalLinkView
    virtual const ShellInfo& getShell() const override { return shell; }
    virtual int getNumNodes() const override { return (int)nodes.size(); }
    virtual int getNumSatellites() const override { return numSatellites; }
    virtual const NodeInfo& getNode(int node) const override;
    virtual int findNode(const cModule *module) const override;
    virtual const std::vector<LinkInfo>& getLinks() const override;
    virtual const std::vector<int>& getLinksOf(int node) const override;
    virtual inet::Coord getPosition(int node) const override;
    virtual inet::Coord getVelocity(int node) const override;
    virtual double getLength(int link) const override;
    virtual double getDelay(int link) const override;
    virtual long getVersion() const override { return version; }

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    using cListener::receiveSignal;
    virtual void receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details) override;

    void readShell();
    void discoverNodes();
    void discoverProviders(cModule *module);

    // marks the view stale and schedules the announcement
    void changed();
    void rebuild() const;

    void emitCounts();

    // compares the view with the network itself; returns the mismatches
    long checkConsistency();
};

#endif
