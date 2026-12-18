// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ProbeMonitor.h

#ifndef __NETAIRSAT_PROBEMONITOR_H
#define __NETAIRSAT_PROBEMONITOR_H

#include <omnetpp.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ProbeLog.h"

using namespace omnetpp;

//
// Instrumentation of the INET probes, see ProbeMonitor.ned: runs the
// script, listens to drops, interface state changes and sent messages
// network-wide, and accounts for one flow.
//
class ProbeMonitor : public cSimpleModule, public cListener
{
  protected:
    struct Action
    {
        simtime_t time;
        std::vector<std::string> args;
        std::string text;
    };

    struct Watch
    {
        std::string node;
        std::string interface;
        simtime_t interval;
    };

    ProbeLog log;

    std::vector<Action> actions;
    std::map<cMessage *, size_t> actionTimers;
    std::map<cMessage *, Watch> watchTimers;

    std::vector<std::string> countPatterns;
    std::set<simsignal_t> countSignalIds;

    // (signal, sender, receiver, packet name) -> messages
    std::map<std::string, long> counts;

    // (node, reason, packet name) -> drops
    std::map<std::string, long> drops;
    long dropsLogged = 0;
    int logLimit = 100;

    simsignal_t packetDroppedSignal;
    simsignal_t interfaceStateChangedSignal;
    simsignal_t packetSentSignal;
    simsignal_t packetReceivedSignal;

    cModule *senderApp = nullptr;
    cModule *receiverApp = nullptr;
    std::string flowPacket;
    long flowSent = 0;
    long flowReceived = 0;
    long flowDropped = 0;

    std::vector<std::pair<cComponent *, simsignal_t>> subscriptions;

  public:
    virtual ~ProbeMonitor();

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    virtual void receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details) override;

    void subscribeTo(cComponent *component, simsignal_t signal);
    void parseScript(const char *script);
    void execute(const Action& action);

    // a module by its path relative to the network; error if there is none
    cModule *findModule(const std::string& path) const;

    // one half of a gate written as "<module>.<gate>[<index>]"
    cGate *gateHalf(const std::string& spec, cGate::Type type) const;

    void connect(const std::string& a, const std::string& b, double datarate, simtime_t delay);
    void disconnect(const std::string& a);
    void setDisabled(const std::string& a, bool disabled);
    void addRoutes(const std::string& node, const std::string& destination, const std::string& interface);
    void addRoutes6(const std::string& node, const std::string& destination, const std::string& interface);
    void setAddress(const std::string& node, const std::string& interface, const std::string& address);
    void dump(const std::string& node);
    std::string interfaceState(const std::string& node, const std::string& interface) const;

    bool counted(const std::string& packetName) const;
};

#endif
