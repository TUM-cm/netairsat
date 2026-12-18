// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include <map>
#include <utility>
#include <vector>

#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IRoute.h"
#include "inet/networklayer/ipv4/IIpv4RoutingTable.h"
#include "inet/networklayer/ipv4/Ipv4Route.h"

#include "IRouteInstaller.h"

using namespace omnetpp;
using namespace inet;

//
// See Ipv4RouteInstaller.ned.
//
class Ipv4RouteInstaller : public cSimpleModule, public IRouteInstaller
{
  protected:
    // per node of the view, its IPv4 routing table (nullptr: none)
    std::vector<IIpv4RoutingTable *> tables;
    int metric = 1;

    typedef std::pair<uint32_t, int> PrefixKey;     // network address, length

  public:
    virtual Result install(const RoutingGraph& graph, const NextHops& hops,
                           const IGlobalLinkView& view, const IAddressPlan& plan) override;
    virtual int lookup(int node, int destination, const IGlobalLinkView& view, const IAddressPlan& plan) override;
    virtual bool hasTables(const IGlobalLinkView& view) override;
    virtual const char *getFamily() const override { return "ipv4"; }

  protected:
    virtual void initialize() override { metric = par("metric").intValue(); }
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("Ipv4RouteInstaller receives no messages"); }

    IIpv4RoutingTable *table(int node, const IGlobalLinkView& view);
};

Define_Module(Ipv4RouteInstaller);

IIpv4RoutingTable *Ipv4RouteInstaller::table(int node, const IGlobalLinkView& view)
{
    if ((int)tables.size() != view.getNumNodes())
    {
        tables.assign(view.getNumNodes(), nullptr);

        for (int n = 0; n < view.getNumNodes(); n++)
            tables[n] = L3AddressResolver().findIpv4RoutingTableOf(view.getNode(n).module);
    }

    return tables[node];
}

bool Ipv4RouteInstaller::hasTables(const IGlobalLinkView& view)
{
    for (int n = 0; n < view.getNumNodes(); n++)
        if (table(n, view))
            return true;

    return false;
}

IRouteInstaller::Result Ipv4RouteInstaller::install(const RoutingGraph& graph, const NextHops& hops,
                                                    const IGlobalLinkView& view, const IAddressPlan& plan)
{
    Result result;

    for (int n = 0; n < graph.numNodes; n++)
    {
        IIpv4RoutingTable *routingTable = table(n, view);

        if (!routingTable)
            continue;

        const NodeInfo& node = view.getNode(n);

        // what the computation wants: prefix -> interface
        std::map<PrefixKey, int> desired;

        for (size_t k = 0; k < graph.destinations.size(); k++)
        {
            int destination = graph.destinations[k];
            int edge = hops.edge[n][k];

            if (destination == n || edge < 0)
                continue;

            int interfaceId = graph.out[n][edge].interfaceId;

            for (const auto& prefix : plan.getPrefixes(view.getNode(destination).module))
                desired[PrefixKey(prefix.address.getInt(), prefix.length)] = interfaceId;
        }

        // what the table holds of ours
        std::map<PrefixKey, Ipv4Route *> existing;

        for (int i = 0; i < routingTable->getNumRoutes(); i++)
        {
            Ipv4Route *route = routingTable->getRoute(i);

            if (route->getSource() == this)
                existing[PrefixKey(route->getDestination().getInt(), route->getNetmask().getNetmaskLength())] = route;
        }

        for (const auto& entry : existing)
        {
            if (!desired.count(entry.first))
            {
                routingTable->deleteRoute(entry.second);
                result.removed++;
            }
        }

        for (const auto& entry : desired)
        {
            NetworkInterface *ie = node.interfaces->getInterfaceById(entry.second);
            auto it = existing.find(entry.first);

            if (it != existing.end())
            {
                if (it->second->getInterface() != ie)
                {
                    it->second->setInterface(ie);
                    result.changed++;
                }
                else
                    result.unchanged++;

                continue;
            }

            auto *route = new Ipv4Route();
            route->setDestination(Ipv4Address(entry.first.first));
            route->setNetmask(Ipv4Address::makeNetmask(entry.first.second));
            route->setGateway(Ipv4Address::UNSPECIFIED_ADDRESS);
            route->setInterface(ie);
            route->setSourceType(IRoute::MANUAL);
            route->setSource(this);
            route->setMetric(metric);

            routingTable->addRoute(route);
            result.added++;
        }
    }

    return result;
}

int Ipv4RouteInstaller::lookup(int node, int destination, const IGlobalLinkView& view, const IAddressPlan& plan)
{
    IIpv4RoutingTable *routingTable = table(node, view);

    if (!routingTable)
        return -1;

    Ipv4Address address = plan.getRouterAddress(view.getNode(destination).module);
    Ipv4Route *route = routingTable->findBestMatchingRoute(address);

    return route && route->getInterface() ? route->getInterface()->getInterfaceId() : -1;
}
