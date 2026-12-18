// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include <map>
#include <utility>
#include <vector>

#include "inet/common/INETDefs.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IRoute.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6Route.h"
#include "inet/networklayer/ipv6/Ipv6RoutingTable.h"
#endif

#include "IRouteInstaller.h"

using namespace omnetpp;
using namespace inet;

//
// See Ipv6RouteInstaller.ned.
//
class Ipv6RouteInstaller : public cSimpleModule, public IRouteInstaller
{
  protected:
#ifdef INET_WITH_IPv6
    // per node of the view, its IPv6 routing table (nullptr: none)
    std::vector<Ipv6RoutingTable *> tables;
    bool anyTable = false;
#endif
    int metric = 1;

#ifdef INET_WITH_IPv6
    typedef std::pair<Ipv6Address, int> PrefixKey;  // network address, length
#endif

  public:
    virtual Result install(const RoutingGraph& graph, const NextHops& hops,
                           const IGlobalLinkView& view, const IAddressPlan& plan) override;
    virtual int lookup(int node, int destination, const IGlobalLinkView& view, const IAddressPlan& plan) override;
    virtual bool hasTables(const IGlobalLinkView& view) override;
    virtual const char *getFamily() const override { return "ipv6"; }

  protected:
    virtual void initialize() override { metric = par("metric").intValue(); }
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("Ipv6RouteInstaller receives no messages"); }

#ifdef INET_WITH_IPv6
    Ipv6RoutingTable *table(int node, const IGlobalLinkView& view);
#endif
};

Define_Module(Ipv6RouteInstaller);

#ifdef INET_WITH_IPv6

Ipv6RoutingTable *Ipv6RouteInstaller::table(int node, const IGlobalLinkView& view)
{
    if ((int)tables.size() != view.getNumNodes())
    {
        tables.assign(view.getNumNodes(), nullptr);
        anyTable = false;

        for (int n = 0; n < view.getNumNodes(); n++)
        {
            tables[n] = L3AddressResolver().findIpv6RoutingTableOf(view.getNode(n).module);
            anyTable |= tables[n] != nullptr;
        }
    }

    return tables[node];
}

bool Ipv6RouteInstaller::hasTables(const IGlobalLinkView& view)
{
    if (view.getNumNodes() > 0)
        table(0, view);

    return anyTable;
}

IRouteInstaller::Result Ipv6RouteInstaller::install(const RoutingGraph& graph, const NextHops& hops,
                                                    const IGlobalLinkView& view, const IAddressPlan& plan)
{
    Result result;

    for (int n = 0; n < graph.numNodes; n++)
    {
        Ipv6RoutingTable *routingTable = table(n, view);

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

            for (const auto& prefix : plan.getPrefixes6(view.getNode(destination).module))
                desired[PrefixKey(prefix.address, prefix.length)] = interfaceId;
        }

        // what the table holds of ours (fewer than installed if INET deleted
        // some on a carrier loss)
        std::map<PrefixKey, Ipv6Route *> existing;

        for (int i = 0; i < routingTable->getNumRoutes(); i++)
        {
            Ipv6Route *route = routingTable->getRoute(i);

            if (route->getSource() == this)
                existing[PrefixKey(route->getDestPrefix(), route->getPrefixLength())] = route;
        }

        bool touched = false;

        for (const auto& entry : existing)
        {
            if (!desired.count(entry.first))
            {
                routingTable->deleteRoute(entry.second);
                result.removed++;
                touched = true;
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
                    touched = true;
                }
                else
                    result.unchanged++;

                continue;
            }

            auto *route = new Ipv6Route(entry.first.first, entry.first.second, IRoute::MANUAL);
            route->setInterface(ie);
            route->setNextHop(Ipv6Address::UNSPECIFIED_ADDRESS);
            route->setMetric(metric);
            route->setSource(this);

            routingTable->addRoute(route);
            result.added++;
        }

        // the destination cache may still hold a deleted route's or the old
        // interface (addRoute purges it, deleteRoute and setInterface do not)
        if (touched)
            routingTable->purgeDestCache();
    }

    return result;
}

int Ipv6RouteInstaller::lookup(int node, int destination, const IGlobalLinkView& view, const IAddressPlan& plan)
{
    Ipv6RoutingTable *routingTable = table(node, view);

    if (!routingTable)
        return -1;

    Ipv6Address address = plan.getRouterAddress6(view.getNode(destination).module);
    const Ipv6Route *route = routingTable->doLongestPrefixMatch(address);

    return route && route->getInterface() ? route->getInterface()->getInterfaceId() : -1;
}

#else

IRouteInstaller::Result Ipv6RouteInstaller::install(const RoutingGraph&, const NextHops&, const IGlobalLinkView&, const IAddressPlan&)
{
    return Result();
}

int Ipv6RouteInstaller::lookup(int, int, const IGlobalLinkView&, const IAddressPlan&)
{
    return -1;
}

bool Ipv6RouteInstaller::hasTables(const IGlobalLinkView&)
{
    return false;
}

#endif
