// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "CentralRoutingController.h"

#include <chrono>
#include <sstream>

#include "inet/common/InitStages.h"

Define_Module(CentralRoutingController);

static const double SPEED_OF_LIGHT_M_S = 299792458.0;

CentralRoutingController::~CentralRoutingController()
{
    cancelAndDelete(recomputeTimer);
    cancelAndDelete(periodicTimer);

    for (auto& pair : pairs)
    {
        delete pair.delay;
        delete pair.hops;
    }

    cModule *network = getSimulation()->getSystemModule();

    if (network && network->isSubscribed(linkStateChangedSignal, this))
        network->unsubscribe(linkStateChangedSignal, this);
}

int CentralRoutingController::numInitStages() const
{
    return inet::NUM_INIT_STAGES;
}

void CentralRoutingController::initialize(int stage)
{
    // after the link state service and the address plan
    if (stage != inet::INITSTAGE_LAST)
        return;

    recomputeInterval = par("recomputeInterval");
    pairStatsInterval = par("pairStatsInterval");
    checkForwarding = par("checkForwarding");
    checkFatal = par("checkFatal");
    checkInterval = par("checkInterval");

    view = dynamic_cast<IGlobalLinkView *>(findModuleByPath(par("linkStateModule").stringValue()));
    plan = dynamic_cast<IAddressPlan *>(findModuleByPath(par("addressingModule").stringValue()));
    policy = dynamic_cast<IRoutingPolicy *>(findModuleByPath(par("policyModule").stringValue()));

    if (!view)
        throw cRuntimeError("'%s' is not a LinkStateService (linkStateModule)", par("linkStateModule").stringValue());
    if (!plan)
        throw cRuntimeError("'%s' is not an AddressPlan (addressingModule)", par("addressingModule").stringValue());
    if (!policy)
        throw cRuntimeError("'%s' is not a routing policy (policyModule)", par("policyModule").stringValue());

    for (const auto& path : cStringTokenizer(par("installerModules").stringValue()).asVector())
    {
        auto installer = dynamic_cast<IRouteInstaller *>(findModuleByPath(path.c_str()));

        if (!installer)
            throw cRuntimeError("'%s' is not a route installer (installerModules)", path.c_str());

        installers.push_back(installer);
    }

    destinationIndex.assign(view->getNumNodes(), -1);

    for (int n = 0; n < view->getNumNodes(); n++)
    {
        if (view->getNode(n).isTerminal())
        {
            destinationIndex[n] = (int)terminals.size();
            terminals.push_back(n);
        }
    }

    // the statistics of every ordered pair of terminals
    pairs.resize(terminals.size() * terminals.size());

    for (size_t s = 0; s < terminals.size(); s++)
    {
        for (size_t d = 0; d < terminals.size(); d++)
        {
            if (s == d)
                continue;

            std::string name = std::string(view->getNode(terminals[s]).module->getFullName()) + "->"
                               + view->getNode(terminals[d]).module->getFullName();

            PairStats& pair = pairs[s * terminals.size() + d];
            pair.delay = new cOutVector(("pathDelay " + name).c_str());
            pair.delay->setUnit("s");
            pair.hops = new cOutVector(("pathHops " + name).c_str());
        }
    }

    linkStateChangedSignal = registerSignal("linkStateChanged");
    recomputationTimeSignal = registerSignal("recomputationTime");
    routesChangedSignal = registerSignal("routesChanged");
    reachablePairsSignal = registerSignal("reachablePairs");
    unreachablePairsSignal = registerSignal("unreachablePairs");
    forwardingProblemsSignal = registerSignal("forwardingProblems");

    // the link state service emits linkStateChanged on itself; listening at
    // the network catches it wherever the service is
    getSimulation()->getSystemModule()->subscribe(linkStateChangedSignal, this);

    recomputeTimer = new cMessage("recomputeRoutes");
    scheduleRecomputation();

    if (recomputeInterval > 0)
    {
        periodicTimer = new cMessage("periodicRecompute");
        scheduleAfter(recomputeInterval, periodicTimer);
    }

    EV_INFO << "Central routing: " << terminals.size() << " destination terminals, "
            << installers.size() << " installer(s), recomputation every "
            << (recomputeInterval > 0 ? recomputeInterval.str() + " s" : std::string("change only")) << endl;
}

void CentralRoutingController::receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details)
{
    Enter_Method_Silent();

    if (signalID == linkStateChangedSignal)
        scheduleRecomputation();
}

void CentralRoutingController::scheduleRecomputation()
{
    // several changes at the same simulation time cost one recomputation
    if (!recomputeTimer->isScheduled())
        scheduleAt(simTime(), recomputeTimer);
}

void CentralRoutingController::handleMessage(cMessage *msg)
{
    if (msg == recomputeTimer)
        recompute();
    else if (msg == periodicTimer)
    {
        scheduleRecomputation();
        scheduleAfter(recomputeInterval, periodicTimer);
    }
    else
        throw cRuntimeError("Unexpected message %s", msg->getName());
}

void CentralRoutingController::buildGraph()
{
    graph = RoutingGraph();
    graph.numNodes = view->getNumNodes();
    graph.numSatellites = view->getNumSatellites();
    graph.transit.assign(graph.numNodes, false);
    graph.destinations = terminals;
    graph.out.assign(graph.numNodes, std::vector<RoutingEdge>());

    for (int n = 0; n < graph.numNodes; n++)
    {
        const NodeInfo& node = view->getNode(n);
        graph.transit[n] = node.isSatellite() || node.mode == "router";
    }

    for (const LinkInfo& link : view->getLinks())
    {
        if (!link.enabled || link.draining || link.aInterfaceId < 0 || link.bInterfaceId < 0)
            continue;

        double length = view->getLength(link.id);

        auto datarateOf = [](cGate *out) {
            auto channel = dynamic_cast<cDatarateChannel *>(out->getChannel());
            return channel ? channel->getDatarate() : 0.0;
        };

        RoutingEdge ab;
        ab.from = link.a;
        ab.to = link.b;
        ab.linkId = link.id;
        ab.interfaceId = link.aInterfaceId;
        ab.lengthM = length;
        ab.datarate = datarateOf(link.aOut);
        ab.kind = link.kind;

        RoutingEdge ba = ab;
        ba.from = link.b;
        ba.to = link.a;
        ba.interfaceId = link.bInterfaceId;
        ba.datarate = datarateOf(link.bOut);

        ab.reverse = (int)graph.out[link.b].size();
        ba.reverse = (int)graph.out[link.a].size();

        graph.out[link.a].push_back(ab);
        graph.out[link.b].push_back(ba);
    }
}

void CentralRoutingController::recompute()
{
    auto start = std::chrono::steady_clock::now();

    buildGraph();
    hops = policy->compute(graph);

    IRouteInstaller::Result total;

    for (auto installer : installers)
    {
        IRouteInstaller::Result result = installer->install(graph, hops, *view, *plan);
        total.added += result.added;
        total.changed += result.changed;
        total.removed += result.removed;
        total.unchanged += result.unchanged;
    }

    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    recomputations++;

    emit(recomputationTimeSignal, seconds);
    emit(routesChangedSignal, total.added + total.changed + total.removed);

    recordPairs();

    bool checkNow = checkForwarding && (lastCheck < 0 || simTime() - lastCheck >= checkInterval);
    long problems = 0;

    if (checkNow)
    {
        lastCheck = simTime();
        checks++;
        problems = checkTables();
    }

    EV_DETAIL << "Routes recomputed at t=" << simTime() << " in " << seconds * 1000 << " ms: "
              << total.added << " added, " << total.changed << " changed, " << total.removed << " removed, "
              << total.unchanged << " unchanged" << (checkNow ? ", " + std::to_string(problems) + " forwarding problems" : std::string())
              << endl;
}

long CentralRoutingController::checkTables()
{
    long problems = 0;

    auto report = [&](const std::string& what) {
        if (problems < 20)
            EV_WARN << "Forwarding check at t=" << simTime() << ": " << what << endl;
        problems++;
    };

    auto nameOf = [&](int n) { return std::string(view->getNode(n).module->getFullName()); };

    for (auto installer : installers)
    {
        // a family no node has (e.g. IPv6 with hasIpv6 = false)
        if (!installer->hasTables(*view))
            continue;

        for (size_t k = 0; k < terminals.size(); k++)
        {
            int destination = terminals[k];

            // per node: the next node by its installed table (-1: no route)
            std::vector<int> next(graph.numNodes, -1);

            for (int n = 0; n < graph.numNodes; n++)
            {
                if (n == destination)
                    continue;

                int interfaceId = installer->lookup(n, destination, *view, *plan);
                int expected = hops.edge[n][k] >= 0 ? graph.out[n][hops.edge[n][k]].to : -1;

                if (interfaceId >= 0)
                {
                    for (const RoutingEdge& edge : graph.out[n])
                        if (edge.interfaceId == interfaceId)
                            next[n] = edge.to;

                    if (next[n] < 0)
                    {
                        report(std::string(installer->getFamily()) + " " + nameOf(n) + " -> " + nameOf(destination)
                               + ": the route leaves by an interface without a usable link");
                        continue;
                    }
                }

                // only nodes the policy reaches need a route; a node without
                // one may still hold a matching route of others (e.g. a
                // connected subnet), which is not ours to judge
                if (expected >= 0 && next[n] != expected)
                    report(std::string(installer->getFamily()) + " " + nameOf(n) + " -> " + nameOf(destination)
                           + ": the table forwards to " + (next[n] >= 0 ? nameOf(next[n]) : std::string("nothing"))
                           + ", the policy to " + nameOf(expected));
            }

            // following the tables from every node the policy reaches: the
            // destination, without a loop (state: 0 unknown, 1 on the current
            // walk, 2 reaches the destination, 3 known to fail)
            std::vector<int> state(graph.numNodes, 0);
            state[destination] = 2;

            for (int n = 0; n < graph.numNodes; n++)
            {
                if (state[n] != 0 || hops.edge[n][k] < 0)
                    continue;

                std::vector<int> walk;
                int current = n;

                while (current >= 0 && state[current] == 0)
                {
                    state[current] = 1;
                    walk.push_back(current);
                    current = next[current];
                }

                bool reaches = current >= 0 && state[current] == 2;

                // a walk ending in a node known to fail was reported with it
                if (!reaches && !(current >= 0 && state[current] == 3))
                    report(std::string(installer->getFamily()) + " " + nameOf(n) + " -> " + nameOf(destination) + ": "
                           + (current >= 0 ? "a loop at " + nameOf(current) : std::string("a dead end at ") + nameOf(walk.back())));

                // the nodes on the walk share its outcome
                for (int w : walk)
                    state[w] = reaches ? 2 : 3;
            }
        }
    }

    totalProblems += problems;
    emit(forwardingProblemsSignal, problems);

    if (problems > 0 && checkFatal)
        throw cRuntimeError("Forwarding check: %ld problems (see the log)", problems);

    return problems;
}

void CentralRoutingController::recordPairs()
{
    long reachable = 0, unreachable = 0;
    size_t numTerminals = terminals.size();

    for (size_t s = 0; s < numTerminals; s++)
    {
        for (size_t d = 0; d < numTerminals; d++)
        {
            if (s == d)
                continue;

            PairStats& pair = pairs[s * numTerminals + d];

            // the path by the policy's next hops
            std::vector<int> path;
            double lengthM = 0;
            int current = terminals[s];

            path.push_back(current);

            while (current != terminals[d] && hops.edge[current][d] >= 0 && (int)path.size() <= graph.numNodes)
            {
                const RoutingEdge& edge = graph.out[current][hops.edge[current][d]];
                lengthM += edge.lengthM;
                current = edge.to;
                path.push_back(current);
            }

            bool reached = current == terminals[d];
            pair.reachable = reached;

            if (!reached)
                path.clear();

            reached ? reachable++ : unreachable++;

            bool changed = path != pair.lastPath;

            if (changed && !pair.lastPath.empty())
                pair.pathChanges++;

            if (changed || pair.lastRecorded < 0 || simTime() - pair.lastRecorded >= pairStatsInterval)
            {
                if (reached)
                {
                    pair.delay->record(lengthM / SPEED_OF_LIGHT_M_S);
                    pair.hops->record((double)path.size() - 1);
                }
                else
                {
                    pair.delay->record(-1);
                    pair.hops->record(-1);
                }

                pair.lastRecorded = simTime();
            }

            pair.lastPath = path;
        }
    }

    emit(reachablePairsSignal, reachable);
    emit(unreachablePairsSignal, unreachable);
}

bool CentralRoutingController::getPath(int source, int destination, std::vector<int>& path, double& delay) const
{
    path.clear();
    delay = 0;

    if (source < 0 || destination < 0 || destination >= (int)destinationIndex.size()
        || destinationIndex[destination] < 0 || hops.edge.empty() || source >= (int)hops.edge.size())
        return false;

    int k = destinationIndex[destination];
    int current = source;
    double lengthM = 0;

    path.push_back(current);

    while (current != destination && hops.edge[current][k] >= 0 && (int)path.size() <= graph.numNodes)
    {
        const RoutingEdge& edge = graph.out[current][hops.edge[current][k]];
        lengthM += edge.lengthM;
        current = edge.to;
        path.push_back(current);
    }

    if (current != destination)
    {
        path.clear();
        return false;
    }

    delay = lengthM / SPEED_OF_LIGHT_M_S;
    return true;
}

void CentralRoutingController::finish()
{
    recordScalar("recomputations", recomputations);
    recordScalar("forwardingChecks", checks);
    recordScalar("forwardingProblems", totalProblems);

    size_t numTerminals = terminals.size();

    for (size_t s = 0; s < numTerminals; s++)
        for (size_t d = 0; d < numTerminals; d++)
            if (s != d)
                recordScalar((std::string("pathChanges ") + view->getNode(terminals[s]).module->getFullName() + "->"
                              + view->getNode(terminals[d]).module->getFullName()).c_str(),
                             pairs[s * numTerminals + d].pathChanges);
}
