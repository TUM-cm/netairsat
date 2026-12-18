// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include <map>
#include <vector>

#include "inet/common/INETDefs.h"

#include "../Addressing/IAddressPlan.h"
#include "../Central/IRoutingPaths.h"
#include "../LinkState/IGlobalLinkView.h"
#include "../LinkState/INeighbourView.h"
#include "IForwardingProtocol.h"
#include "IHeaderCarrier.h"

using namespace omnetpp;
using namespace inet;

//
// See SourceRouting.ned.
//
class SourceRouting : public cSimpleModule, public IForwardingProtocol
{
  protected:
    IRoutingPaths *paths = nullptr;
    int routingType = 253;
    bool brokenPathByRoutingTable = false;

  public:
    virtual ForwardingDecision forward(Packet *packet, const ForwardingContext& context) override;

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("SourceRouting receives no messages"); }

    ForwardingDecision ingress(Packet *packet, const ForwardingContext& context);
    ForwardingDecision transit(Packet *packet, const ForwardingContext& context);

    // this node's interface towards a neighbour (by its view index), over an
    // enabled link; -1: none
    int interfaceTowards(const ForwardingContext& context, int neighbour) const;

    ForwardingDecision broken(const char *reason) const;
};

Define_Module(SourceRouting);

void SourceRouting::initialize()
{
    routingType = par("routingType").intValue();

    std::string onBrokenPath = par("onBrokenPath").stdstringValue();

    if (onBrokenPath != "drop" && onBrokenPath != "routingTable")
        throw cRuntimeError("onBrokenPath must be \"drop\" or \"routingTable\", not \"%s\"", onBrokenPath.c_str());

    brokenPathByRoutingTable = onBrokenPath == "routingTable";
}

ForwardingDecision SourceRouting::forward(Packet *packet, const ForwardingContext& context)
{
    if (!paths)
    {
        // the path service, at the first packet (complete only after
        // initialization); the nodes by their router addresses come from the
        // address plan, one lookup for all nodes
        const char *path = par("routingPathsModule").stringValue();
        paths = dynamic_cast<IRoutingPaths *>(getSimulation()->getSystemModule()->findModuleByPath((std::string(".") + path).c_str()));

        if (!paths)
            throw cRuntimeError("'%s' is no path service (routingPathsModule)", path);
    }

    switch (context.stage)
    {
        case ForwardingStage::INGRESS: return ingress(packet, context);
        case ForwardingStage::TRANSIT: return transit(packet, context);
        case ForwardingStage::EGRESS: return ForwardingDecision::routingTable();
    }

    return ForwardingDecision::routingTable();
}

int SourceRouting::interfaceTowards(const ForwardingContext& context, int neighbour) const
{
    for (const Neighbour& n : context.neighbours->getNeighbours())
        if (n.node == neighbour && n.up)
            return n.interfaceId;

    return -1;
}

ForwardingDecision SourceRouting::broken(const char *reason) const
{
    return brokenPathByRoutingTable ? ForwardingDecision::routingTable() : ForwardingDecision::drop(reason);
}

ForwardingDecision SourceRouting::ingress(Packet *packet, const ForwardingContext& context)
{
    // a packet that already has a header was routed by someone else
    if (context.carrier->has(packet))
        return ForwardingDecision::routingTable();

    std::vector<int> path;
    double delay;

    if (!paths->getPath(context.node, context.destinationTerminal, path, delay) || path.size() < 2)
        return ForwardingDecision::drop("no path to the destination terminal");

    RoutingSegments segments;
    segments.type = routingType;

    for (size_t i = 1; i < path.size(); i++)
        segments.segments.push_back(context.plan->getRouterAddress6(context.view->getNode(path[i]).module));

    // segments left stays 0: the nodes find themselves in the list, and the
    // header is gone before any Ipv6 would process it (egress)
    context.carrier->attach(packet, segments);

    int interfaceId = interfaceTowards(context, path[1]);

    return interfaceId >= 0 ? ForwardingDecision::send(interfaceId) : broken("first hop of the source route not linked");
}

ForwardingDecision SourceRouting::transit(Packet *packet, const ForwardingContext& context)
{
    RoutingSegments segments;

    if (!context.carrier->peek(packet, segments) || segments.type != routingType)
        return ForwardingDecision::routingTable();

    Ipv6Address self = context.plan->getRouterAddress6(context.self->module);
    size_t i = 0;

    while (i < segments.segments.size() && segments.segments[i] != self)
        i++;

    if (i == segments.segments.size())
        return ForwardingDecision::drop("not on its source route");

    if (i + 1 == segments.segments.size())
        return ForwardingDecision::routingTable();     // the last segment: this node is the destination

    const cModule *nextModule = context.plan->findNodeByRouterAddress6(segments.segments[i + 1]);
    int next = nextModule ? context.view->findNode(nextModule) : -1;

    if (next < 0)
        return ForwardingDecision::drop("unknown node in its source route");

    int interfaceId = interfaceTowards(context, next);

    return interfaceId >= 0 ? ForwardingDecision::send(interfaceId) : broken("next hop of the source route not linked");
}
