// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ProbeHook.h

#ifndef __NETAIRSAT_PROBEHOOK_H
#define __NETAIRSAT_PROBEHOOK_H

#include <omnetpp.h>

#include <map>
#include <string>
#include <vector>

#include "inet/common/INETDefs.h"
#include "inet/common/packet/Packet.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/contract/INetfilter.h"

#include "ProbeLog.h"

using namespace omnetpp;

//
// A netfilter hook of the INET probes, see ProbeHook.ned.
//
class ProbeHook : public cSimpleModule, public inet::NetfilterBase::HookBase
{
  protected:
    ProbeLog log;

    std::string family;
    std::string hookPoint;
    std::string action;
    simtime_t holdTime;
    int logLimit = 20;

    inet::INetfilter *netfilter = nullptr;
    cModule *node = nullptr;
    inet::IInterfaceTable *interfaces = nullptr;
    inet::IInterfaceTable *destinationInterfaces = nullptr;

    // the interfaces towards the target neighbours, in the order of targets
    std::vector<int> targetInterfaces;
    std::vector<std::string> targetNames;

    // held packets (owned by the network protocol) by their reinjection timer
    std::map<cMessage *, const inet::Packet *> held;
    std::map<cMessage *, simtime_t> heldSince;

    long matched = 0;
    long acted = 0;
    long copiesSent = 0;
    long logged = 0;

  public:
    virtual ~ProbeHook();

    virtual Result datagramPreRoutingHook(inet::Packet *datagram) override { return handle(datagram, "prerouting"); }
    virtual Result datagramForwardHook(inet::Packet *datagram) override { return handle(datagram, "forward"); }
    virtual Result datagramPostRoutingHook(inet::Packet *datagram) override { return handle(datagram, "postrouting"); }
    virtual Result datagramLocalInHook(inet::Packet *datagram) override { return handle(datagram, "localin"); }
    virtual Result datagramLocalOutHook(inet::Packet *datagram) override { return handle(datagram, "localout"); }

  protected:
    virtual int numInitStages() const override;
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override;
    virtual void finish() override;

    Result handle(inet::Packet *packet, const char *point);

    // whether the packet is for the destination node
    bool matches(const inet::Packet *packet) const;

    // the interface request currently on the packet, -1: none
    int requestedInterface(const inet::Packet *packet) const;
    void requestInterface(inet::Packet *packet, int interfaceId);

    void replicate(inet::Packet *packet);
    void modifyHeader(inet::Packet *packet);

    std::string describe(const inet::Packet *packet) const;
    std::string interfaceName(int interfaceId) const;
    void note(const std::string& text);
};

#endif
