// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <map>
#include <vector>

#include "inet/common/INETDefs.h"

#include "../Addressing/IAddressPlan.h"
#include "../LinkState/IGlobalLinkView.h"
#include "../LinkState/INeighbourView.h"
#include "IForwardingProtocol.h"
#include "IHeaderCarrier.h"

using namespace omnetpp;
using namespace inet;

//
// See DraRouting.ned.
//
class DraRouting : public cSimpleModule, public IForwardingProtocol
{
  protected:
    static const int BY_ROUTING_TABLE = 255;     // segments left: greedy given up

    int routingType = 254;
    int maxRetargets = 3;
    bool noProgressByRoutingTable = true;

    // every node's router address -> its index in the link state view
    std::map<Ipv6Address, int> nodeOf;

    // statistics
    long greedyHops = 0;
    long deliveries = 0;
    long retargets = 0;
    long noProgress = 0;

  public:
    virtual ForwardingDecision forward(Packet *packet, const ForwardingContext& context) override;

  protected:
    virtual void initialize() override;
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("DraRouting receives no messages"); }
    virtual void finish() override;

    ForwardingDecision ingress(Packet *packet, const ForwardingContext& context);
    ForwardingDecision transit(Packet *packet, const ForwardingContext& context);

    // hops between two satellites in the logical grid (orbits plus slots, the
    // shorter way around each ring); INT_MAX if one is not in the grid
    int gridDistance(const IGlobalLinkView& view, int a, int b) const;

    // the satellites the terminal has an enabled GSL to now (the oracle)
    std::vector<int> servingSatellites(const IGlobalLinkView& view, int terminal) const;

    // the one of `targets` closest in the grid to `from`, -1: none
    int closest(const IGlobalLinkView& view, int from, const std::vector<int>& targets) const;

    ForwardingDecision giveUp(Packet *packet, const ForwardingContext& context, RoutingSegments& segments, const char *reason);
};

Define_Module(DraRouting);

void DraRouting::initialize()
{
    routingType = par("routingType").intValue();
    maxRetargets = par("maxRetargets").intValue();

    std::string onNoProgress = par("onNoProgress").stdstringValue();

    if (onNoProgress != "routingTable" && onNoProgress != "drop")
        throw cRuntimeError("onNoProgress must be \"routingTable\" or \"drop\", not \"%s\"", onNoProgress.c_str());

    noProgressByRoutingTable = onNoProgress == "routingTable";

    if (maxRetargets < 0 || maxRetargets >= BY_ROUTING_TABLE)
        throw cRuntimeError("maxRetargets must be 0..%d", BY_ROUTING_TABLE - 1);
}

int DraRouting::gridDistance(const IGlobalLinkView& view, int a, int b) const
{
    const NodeInfo& x = view.getNode(a);
    const NodeInfo& y = view.getNode(b);
    const ShellInfo& shell = view.getShell();

    if (!x.isSatellite() || !y.isSatellite() || x.orbit < 0 || y.orbit < 0 || shell.orbits <= 0 || shell.slots <= 0)
        return INT_MAX;

    int orbits = std::abs(x.orbit - y.orbit);
    int slots = std::abs(x.slot - y.slot);

    return std::min(orbits, shell.orbits - orbits) + std::min(slots, shell.slots - slots);
}

std::vector<int> DraRouting::servingSatellites(const IGlobalLinkView& view, int terminal) const
{
    std::vector<int> satellites;

    for (int id : view.getLinksOf(terminal))
    {
        const LinkInfo& link = view.getLinks()[id];

        if (link.kind == LinkKind::GSL && link.enabled)
            satellites.push_back(link.other(terminal));
    }

    return satellites;
}

int DraRouting::closest(const IGlobalLinkView& view, int from, const std::vector<int>& targets) const
{
    int best = -1, bestDistance = INT_MAX;

    for (int target : targets)
    {
        int distance = gridDistance(view, from, target);

        if (best < 0 || distance < bestDistance)
        {
            best = target;
            bestDistance = distance;
        }
    }

    return best;
}

ForwardingDecision DraRouting::forward(Packet *packet, const ForwardingContext& context)
{
    if (nodeOf.empty())
        for (int n = 0; n < context.view->getNumNodes(); n++)
            nodeOf[context.plan->getRouterAddress6(context.view->getNode(n).module)] = n;

    switch (context.stage)
    {
        case ForwardingStage::INGRESS: return ingress(packet, context);
        case ForwardingStage::TRANSIT: return transit(packet, context);
        case ForwardingStage::EGRESS: return ForwardingDecision::routingTable();
    }

    return ForwardingDecision::routingTable();
}

ForwardingDecision DraRouting::ingress(Packet *packet, const ForwardingContext& context)
{
    if (context.carrier->has(packet))
        return ForwardingDecision::routingTable();

    const IGlobalLinkView& view = *context.view;
    std::vector<int> targets = servingSatellites(view, context.destinationTerminal);

    if (targets.empty())
        return ForwardingDecision::drop("destination terminal without a satellite");

    // the first hop and the target: one of this terminal's satellites and one
    // of the destination's, closest to each other in the grid; among equals
    // the shorter GSL
    const Neighbour *first = nullptr;
    int target = -1, bestDistance = INT_MAX;

    std::vector<Neighbour> neighbours = context.neighbours->getNeighbours();

    for (const Neighbour& n : neighbours)
    {
        if (!n.up || n.role != NodeRole::SATELLITE)
            continue;

        int candidate = closest(view, n.node, targets);
        int distance = gridDistance(view, n.node, candidate);

        if (!first || distance < bestDistance || (distance == bestDistance && n.lengthM < first->lengthM))
        {
            first = &n;
            target = candidate;
            bestDistance = distance;
        }
    }

    if (!first)
        return ForwardingDecision::drop("no satellite in view");

    RoutingSegments segments;
    segments.type = routingType;
    segments.segmentsLeft = 0;      // retargets so far
    segments.segments.push_back(context.plan->getRouterAddress6(view.getNode(target).module));
    segments.segments.push_back(context.plan->getRouterAddress6(view.getNode(context.destinationTerminal).module));

    context.carrier->attach(packet, segments);

    return ForwardingDecision::send(first->interfaceId);
}

ForwardingDecision DraRouting::giveUp(Packet *packet, const ForwardingContext& context, RoutingSegments& segments, const char *reason)
{
    noProgress++;

    if (!noProgressByRoutingTable)
        return ForwardingDecision::drop(reason);

    // by the routing tables from here on, at every node (see the NED)
    segments.segmentsLeft = BY_ROUTING_TABLE;
    context.carrier->update(packet, segments);

    return ForwardingDecision::routingTable();
}

ForwardingDecision DraRouting::transit(Packet *packet, const ForwardingContext& context)
{
    RoutingSegments segments;

    if (!context.carrier->peek(packet, segments) || segments.type != routingType || segments.segments.size() != 2)
        return ForwardingDecision::routingTable();

    if (segments.segmentsLeft == BY_ROUTING_TABLE || !context.self->isSatellite())
        return ForwardingDecision::routingTable();

    const IGlobalLinkView& view = *context.view;
    auto destinationIt = nodeOf.find(segments.segments[1]);
    auto targetIt = nodeOf.find(segments.segments[0]);

    if (destinationIt == nodeOf.end() || targetIt == nodeOf.end())
        return ForwardingDecision::drop("unknown node in its DRA header");

    int destination = destinationIt->second;
    int target = targetIt->second;

    std::vector<Neighbour> neighbours = context.neighbours->getNeighbours();

    // a GSL to the destination: deliver
    for (const Neighbour& n : neighbours)
    {
        if (n.up && n.node == destination)
        {
            deliveries++;
            return ForwardingDecision::send(n.interfaceId);
        }
    }

    // the target no longer serves the destination (or this is the target and
    // its GSL is gone): the destination's current satellite closest to here
    std::vector<int> serving = servingSatellites(view, destination);

    if (std::find(serving.begin(), serving.end(), target) == serving.end() || target == context.node)
    {
        if (serving.empty())
            return ForwardingDecision::drop("destination terminal without a satellite");

        if (segments.segmentsLeft >= maxRetargets)
            return giveUp(packet, context, segments, "too many retargets");

        target = closest(view, context.node, serving);
        segments.segments[0] = context.plan->getRouterAddress6(view.getNode(target).module);
        segments.segmentsLeft++;
        context.carrier->update(packet, segments);
        retargets++;
    }

    // one step closer in the grid: the neighbour nearest to the target,
    // strictly nearer than here; among equals the shortest link
    int here = gridDistance(view, context.node, target);
    const Neighbour *next = nullptr;
    int nextDistance = INT_MAX;

    for (const Neighbour& n : neighbours)
    {
        if (!n.up || n.role != NodeRole::SATELLITE)
            continue;

        int distance = gridDistance(view, n.node, target);

        if (distance < here && (!next || distance < nextDistance || (distance == nextDistance && n.lengthM < next->lengthM)))
        {
            next = &n;
            nextDistance = distance;
        }
    }

    if (!next)
        return giveUp(packet, context, segments, "no neighbour closer in the grid");

    greedyHops++;

    return ForwardingDecision::send(next->interfaceId);
}

void DraRouting::finish()
{
    recordScalar("greedyHops", greedyHops);
    recordScalar("deliveries", deliveries);
    recordScalar("retargets", retargets);
    recordScalar("noProgress", noProgress);
}
