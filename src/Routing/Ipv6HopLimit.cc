// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include <vector>

#include "inet/common/INETDefs.h"
#include "inet/common/InitStages.h"
#include "inet/common/packet/Packet.h"
#include "inet/networklayer/contract/INetfilter.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6Header_m.h"
#include "inet/networklayer/ipv6/Ipv6InterfaceData.h"
#endif

using namespace omnetpp;
using namespace inet;

//
// See Ipv6HopLimit.ned.
//
class Ipv6HopLimitHook : public NetfilterBase::HookBase
{
  public:
    short hopLimit = 255;

    virtual Result datagramPreRoutingHook(Packet *datagram) override { return ACCEPT; }
    virtual Result datagramForwardHook(Packet *datagram) override { return ACCEPT; }
    virtual Result datagramPostRoutingHook(Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalInHook(Packet *datagram) override { return ACCEPT; }
    virtual Result datagramLocalOutHook(Packet *datagram) override;
};

class Ipv6HopLimit : public cSimpleModule
{
  protected:
    std::vector<Ipv6HopLimitHook *> hooks;

  public:
    virtual ~Ipv6HopLimit();

  protected:
    virtual int numInitStages() const override { return NUM_INIT_STAGES; }
    virtual void initialize(int stage) override;
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("Ipv6HopLimit receives no messages"); }
};

Define_Module(Ipv6HopLimit);

INetfilter::IHook::Result Ipv6HopLimitHook::datagramLocalOutHook(Packet *datagram)
{
#ifdef INET_WITH_IPv6
    // Ipv6::encapsulate sets IPv6_DEFAULT_ADVCURHOPLIMIT when nothing asked
    // for another hop limit
    if (datagram->peekAtFront<Ipv6Header>()->getHopLimit() == IPv6_DEFAULT_ADVCURHOPLIMIT)
    {
        auto header = datagram->removeAtFront<Ipv6Header>();
        header->setHopLimit(hopLimit);
        datagram->insertAtFront(header);
    }
#endif
    return ACCEPT;
}

Ipv6HopLimit::~Ipv6HopLimit()
{
    // a hook unregisters itself from the netfilters it is still registered with
    for (auto hook : hooks)
        delete hook;
}

void Ipv6HopLimit::initialize(int stage)
{
    // the nodes' Ipv6 modules exist and are initialized by then; no
    // datagram is originated before the end of initialization
    if (stage != INITSTAGE_LAST)
        return;

    int hopLimit = par("hopLimit").intValue();

    if (hopLimit < 1 || hopLimit > 255)
        throw cRuntimeError("hopLimit must be 1..255, not %d", hopLimit);

    for (cModule::SubmoduleIterator it(getSimulation()->getSystemModule()); !it.end(); ++it)
    {
        auto netfilter = dynamic_cast<INetfilter *>((*it)->findModuleByPath(".ipv6.ipv6"));

        if (!netfilter)
            continue;

        auto hook = new Ipv6HopLimitHook();
        hook->hopLimit = (short)hopLimit;
        netfilter->registerHook(par("hookPriority").intValue(), hook);
        hooks.push_back(hook);
    }

    EV_INFO << "IPv6 hop limit " << hopLimit << " on " << hooks.size() << " nodes" << endl;
}
