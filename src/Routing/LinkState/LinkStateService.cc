// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "LinkStateService.h"

#include <algorithm>
#include <set>
#include <sstream>

#include "inet/common/InitStages.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"

#include "../Addressing/IAddressPlan.h"

Define_Module(LinkStateService);

static const double SPEED_OF_LIGHT_M_S = 299792458.0;

// the network node (a direct submodule of the network) a module is part of
static cModule *nodeOf(cModule *module, cModule *network)
{
    while (module && module->getParentModule() != network)
        module = module->getParentModule();

    return module;
}

// a number from the grid file (readJSON gives integers or doubles)
static double numberOf(const cValue& value)
{
    if (value.getType() == cValue::INT)
        return value.intValue();
    if (value.getType() == cValue::DOUBLE)
        return value.doubleValue();
    return 0;
}

LinkStateService::~LinkStateService()
{
    cancelAndDelete(notifyTimer);
    cancelAndDelete(checkTimer);

    cModule *network = getSimulation()->getSystemModule();

    if (network)
    {
        if (network->isSubscribed(islStateChangedSignal, this))
            network->unsubscribe(islStateChangedSignal, this);
        if (network->isSubscribed(linkChangedSignal, this))
            network->unsubscribe(linkChangedSignal, this);
    }
}

int LinkStateService::numInitStages() const
{
    return inet::NUM_INIT_STAGES;
}

void LinkStateService::initialize(int stage)
{
    // after the network layer and the topology builder have set up the nodes
    if (stage != inet::INITSTAGE_LAST)
        return;

    check = par("check");
    checkFatal = par("checkFatal");

    islStateChangedSignal = registerSignal("islStateChanged");
    linkChangedSignal = registerSignal("linkChanged");
    linkStateChangedSignal = registerSignal("linkStateChanged");
    enabledIslsSignal = registerSignal("enabledIsls");
    disabledIslsSignal = registerSignal("disabledIsls");
    activeGslsSignal = registerSignal("activeGsls");
    checkMismatchesSignal = registerSignal("checkMismatches");

    readShell();
    discoverNodes();
    discoverProviders(getSimulation()->getSystemModule());

    if (providers.empty())
        EV_WARN << "No link state providers found: the view has no links" << endl;

    EV_INFO << "Link state: " << numSatellites << " satellites, " << nodes.size() - numSatellites
            << " terminals, " << providers.size() << " providers; shell " << shell.orbits << " x "
            << shell.slots << ", " << shell.altitudeKm << " km, " << shell.inclinationDeg << " deg" << endl;

    // the providers' changes, wherever they are in the network
    cModule *network = getSimulation()->getSystemModule();
    network->subscribe(islStateChangedSignal, this);
    network->subscribe(linkChangedSignal, this);

    notifyTimer = new cMessage("linkStateChanged");

    // the first announcement (and check) at t = 0, after the terminals' first
    // decisions at the same time
    changed();

    simtime_t checkInterval = par("checkInterval");

    if (check && checkInterval > 0)
    {
        checkTimer = new cMessage("linkStateCheck");
        scheduleAfter(checkInterval, checkTimer);
    }
}

void LinkStateService::readShell()
{
    cModule *gridModule = findModuleByPath(par("gridModule").stringValue());

    if (!gridModule || !gridModule->hasPar("grid"))
        return;

    auto grid = dynamic_cast<const cValueMap *>(gridModule->par("grid").objectValue());

    if (!grid)
        return;

    if (grid->containsKey("orbits"))
        shell.orbits = (int)numberOf(grid->get("orbits"));

    if (grid->containsKey("slots"))
        shell.slots = (int)numberOf(grid->get("slots"));

    if (grid->containsKey("shell"))
    {
        if (auto shellMap = dynamic_cast<const cValueMap *>(grid->get("shell").objectValue()))
        {
            if (shellMap->containsKey("altitude_km"))
                shell.altitudeKm = numberOf(shellMap->get("altitude_km"));

            if (shellMap->containsKey("inclination_deg"))
                shell.inclinationDeg = numberOf(shellMap->get("inclination_deg"));
        }
    }
}

void LinkStateService::discoverNodes()
{
    cModule *network = getSimulation()->getSystemModule();

    auto fill = [&](NodeInfo& node, cModule *module) {
        node.module = module;
        node.mobility = dynamic_cast<inet::IMobility *>(module->getSubmodule("mobility"));
        node.interfaces = inet::L3AddressResolver().findInterfaceTableOf(module);

        if (!node.mobility)
            throw cRuntimeError("%s has no mobility submodule", module->getFullPath().c_str());

        if (!node.interfaces)
            throw cRuntimeError("%s has no interface table", module->getFullPath().c_str());
    };

    // the satellites: the sat[] vector
    for (int i = 0; ; i++)
    {
        cModule *sat = network->getSubmodule("sat", i);

        if (!sat)
            break;

        NodeInfo node;
        node.index = (int)nodes.size();
        node.role = NodeRole::SATELLITE;
        node.roleIndex = i;
        fill(node, sat);

        if (sat->hasPar("planeId"))
            node.orbit = (int)sat->par("planeId").intValue();

        if (sat->hasPar("slotId"))
            node.slot = (int)sat->par("slotId").intValue();

        nodes.push_back(node);
    }

    numSatellites = (int)nodes.size();

    // the address plan, if there is one
    auto addressPlan = dynamic_cast<IAddressPlan *>(findModuleByPath(par("addressingModule").stringValue()));

    // the terminals: every network submodule with a terminalIndex, in its order
    std::vector<cModule *> terminals;

    for (cModule::SubmoduleIterator it(network); !it.end(); ++it)
        if ((*it)->hasPar("terminalIndex"))
            terminals.push_back(*it);

    std::sort(terminals.begin(), terminals.end(), [](cModule *x, cModule *y) {
        return x->par("terminalIndex").intValue() < y->par("terminalIndex").intValue();
    });

    for (size_t t = 0; t < terminals.size(); t++)
    {
        cModule *terminal = terminals[t];

        if (terminal->par("terminalIndex").intValue() != (long)t)
            throw cRuntimeError("The terminals' terminalIndex values are not 0, 1, 2, ...: %s has %d",
                                terminal->getFullPath().c_str(), (int)terminal->par("terminalIndex").intValue());

        NodeInfo node;
        node.index = (int)nodes.size();
        node.roleIndex = (int)t;
        fill(node, terminal);

        std::string kind = terminal->hasPar("terminalKind") ? terminal->par("terminalKind").stdstringValue() : "";

        if (kind == "groundStation")
            node.role = NodeRole::GROUND_STATION;
        else if (kind == "aircraft")
            node.role = NodeRole::AIRCRAFT;
        else if (kind == "userSatellite")
            node.role = NodeRole::USER_SATELLITE;
        else
            throw cRuntimeError("%s: unknown terminalKind '%s'", terminal->getFullPath().c_str(), kind.c_str());

        node.mode = terminal->hasPar("mode") ? terminal->par("mode").stdstringValue() : "endpoint";
        node.prefixes = terminal->hasPar("prefixes") ? terminal->par("prefixes").stdstringValue() : "";

        // the prefixes in effect (the defaults included), from the address plan
        if (addressPlan)
        {
            node.prefixes.clear();

            for (const auto& prefix : addressPlan->getPrefixes(terminal))
                node.prefixes += (node.prefixes.empty() ? "" : " ") + prefix.str();

            for (const auto& prefix : addressPlan->getPrefixes6(terminal))
                node.prefixes += (node.prefixes.empty() ? "" : " ") + prefix.str();
        }

        if (node.mode != "endpoint" && node.mode != "router")
            throw cRuntimeError("%s: mode must be \"endpoint\" or \"router\", not \"%s\"",
                                terminal->getFullPath().c_str(), node.mode.c_str());

        cModule *controller = terminal->findModuleByPath(".groundLink.controller");

        if (controller && controller->hasPar("minElevation"))
            node.minElevationDeg = controller->par("minElevation").doubleValue();

        nodes.push_back(node);
    }

    for (const auto& node : nodes)
        nodeIndex[node.module] = node.index;
}

void LinkStateService::discoverProviders(cModule *module)
{
    if (auto provider = dynamic_cast<ILinkStateProvider *>(module))
        providers.push_back(provider);

    for (cModule::SubmoduleIterator it(module); !it.end(); ++it)
    {
        // a satellite holds no provider; with thousands of them, skip their insides
        int node = findNode(*it);

        if (node >= 0 && nodes[node].isSatellite())
            continue;

        discoverProviders(*it);
    }
}

const NodeInfo& LinkStateService::getNode(int node) const
{
    if (node < 0 || node >= (int)nodes.size())
        throw cRuntimeError("No node %d in the link state view", node);

    return nodes[node];
}

int LinkStateService::findNode(const cModule *module) const
{
    auto it = nodeIndex.find(module);

    return it != nodeIndex.end() ? it->second : -1;
}

const std::vector<LinkInfo>& LinkStateService::getLinks() const
{
    if (!valid)
        rebuild();

    return links;
}

const std::vector<int>& LinkStateService::getLinksOf(int node) const
{
    if (!valid)
        rebuild();

    if (node < 0 || node >= (int)linksOf.size())
        throw cRuntimeError("No node %d in the link state view", node);

    return linksOf[node];
}

inet::Coord LinkStateService::getPosition(int node) const
{
    return getNode(node).mobility->getCurrentPosition();
}

inet::Coord LinkStateService::getVelocity(int node) const
{
    return getNode(node).mobility->getCurrentVelocity();
}

double LinkStateService::getLength(int link) const
{
    const LinkInfo& l = getLinks().at(link);

    return (getPosition(l.a) - getPosition(l.b)).length();
}

double LinkStateService::getDelay(int link) const
{
    return getLength(link) / SPEED_OF_LIGHT_M_S;
}

void LinkStateService::rebuild() const
{
    links.clear();
    linksOf.assign(nodes.size(), std::vector<int>());

    std::vector<ProvidedLink> provided;

    for (auto provider : providers)
        provider->collectLinks(provided);

    for (const auto& p : provided)
    {
        LinkInfo link;
        link.id = (int)links.size();
        link.kind = p.kind;
        link.a = findNode(p.a);
        link.b = findNode(p.b);
        link.aOut = p.aOut;
        link.bOut = p.bOut;
        link.enabled = p.enabled;
        link.draining = p.draining;

        if (link.a < 0 || link.b < 0)
            throw cRuntimeError("A provider reported a link between %s and %s, which are not both network nodes",
                                p.a ? p.a->getFullPath().c_str() : "?", p.b ? p.b->getFullPath().c_str() : "?");

        auto interfaceBehind = [&](int node, cGate *out) {
            inet::NetworkInterface *ie = nodes[node].interfaces->findInterfaceByNodeOutputGateId(out->getId());
            return ie ? ie->getInterfaceId() : -1;
        };

        link.aInterfaceId = interfaceBehind(link.a, p.aOut);
        link.bInterfaceId = interfaceBehind(link.b, p.bOut);

        links.push_back(link);
        linksOf[link.a].push_back(link.id);
        linksOf[link.b].push_back(link.id);
    }

    valid = true;
}

void LinkStateService::changed()
{
    valid = false;
    version++;

    if (!notifyTimer->isScheduled())
        scheduleAt(simTime(), notifyTimer);
}

void LinkStateService::receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details)
{
    Enter_Method_Silent();

    if (signalID == islStateChangedSignal || signalID == linkChangedSignal)
        changed();
}

void LinkStateService::handleMessage(cMessage *msg)
{
    if (msg == notifyTimer)
    {
        emit(linkStateChangedSignal, version);
        emitCounts();

        if (check && par("checkOnChange").boolValue())
            checkConsistency();
    }
    else if (msg == checkTimer)
    {
        checkConsistency();
        scheduleAfter(par("checkInterval"), checkTimer);
    }
    else
        throw cRuntimeError("Unexpected message %s", msg->getName());
}

void LinkStateService::emitCounts()
{
    long enabled = 0, disabled = 0, gsls = 0;

    for (const auto& link : getLinks())
    {
        if (link.kind == LinkKind::GSL)
            gsls++;
        else if (link.enabled)
            enabled++;
        else
            disabled++;
    }

    emit(enabledIslsSignal, enabled);
    emit(disabledIslsSignal, disabled);
    emit(activeGslsSignal, gsls);
}

long LinkStateService::checkConsistency()
{
    cModule *network = getSimulation()->getSystemModule();
    long mismatches = 0;

    auto report = [&](const std::string& what) {
        if (mismatches < 20)
            EV_WARN << "Link state check at t=" << simTime() << ": " << what << endl;
        mismatches++;
    };

    const auto& view = getLinks();

    // every link: both gates connected to each other, the channels and the
    // interfaces in the link's state
    for (const auto& link : view)
    {
        for (int side = 0; side < 2; side++)
        {
            int self = side == 0 ? link.a : link.b;
            int peer = link.other(self);
            cGate *out = link.outGateAt(self);
            std::string name = nodes[self].module->getFullName() + std::string(" -> ") + nodes[peer].module->getFullName()
                               + " (" + linkKindName(link.kind) + ")";

            if (!out->isConnectedOutside())
            {
                report(name + ": gate " + out->getFullName() + " not connected");
                continue;
            }

            cGate *end = out->getPathEndGate();

            if (nodeOf(end->getOwnerModule(), network) != nodes[peer].module)
                report(name + ": gate " + out->getFullName() + " leads elsewhere");

            cChannel *channel = out->getChannel();

            if (channel && channel->par("disabled").boolValue() == link.enabled)
                report(name + ": channel " + (link.enabled ? "disabled" : "enabled") + ", the view says the opposite");

            int interfaceId = link.interfaceAt(self);
            inet::NetworkInterface *ie = interfaceId >= 0 ? nodes[self].interfaces->getInterfaceById(interfaceId) : nullptr;

            if (!ie)
                report(name + ": no interface behind gate " + out->getFullName());
            else if (ie->hasCarrier() != link.enabled)
                report(name + ": interface " + ie->getInterfaceName() + " has carrier=" + std::to_string(ie->hasCarrier())
                       + ", the link is " + (link.enabled ? "enabled" : "disabled"));
        }
    }

    // every node: its neighbours over enabled links, by the view and by
    // scanning its ISL and GSL gates directly
    for (const auto& node : nodes)
    {
        std::multiset<int> scanned;
        std::multiset<int> viewed;

        for (const char *gateName : {"pppg", "gslg"})
        {
            if (!node.module->hasGate(gateName))
                continue;

            int size = node.module->gateSize(gateName);
            std::string half = std::string(gateName) + "$o";

            for (int i = 0; i < size; i++)
            {
                cGate *out = node.module->gate(half.c_str(), i);

                if (!out->isConnectedOutside())
                    continue;

                cChannel *channel = out->getChannel();

                if (channel && channel->par("disabled").boolValue())
                    continue;

                cModule *peer = nodeOf(out->getPathEndGate()->getOwnerModule(), network);
                int peerIndex = findNode(peer);

                if (peerIndex < 0)
                    report(std::string(node.module->getFullName()) + ": gate " + out->getFullName() + " leads to "
                           + (peer ? peer->getFullName() : "?") + ", not a network node");

                scanned.insert(peerIndex);
            }
        }

        for (int linkId : linksOf[node.index])
            if (view[linkId].enabled)
                viewed.insert(view[linkId].other(node.index));

        if (scanned != viewed)
        {
            std::ostringstream what;
            what << node.module->getFullName() << ": neighbours by its gates";

            for (int n : scanned)
                what << " " << (n >= 0 ? nodes[n].module->getFullName() : "?");

            what << ", by the view";

            for (int n : viewed)
                what << " " << nodes[n].module->getFullName();

            report(what.str());
        }
    }

    checks++;
    totalMismatches += mismatches;

    long enabled = 0, disabled = 0, gsls = 0;

    for (const auto& link : view)
    {
        if (link.kind == LinkKind::GSL)
            gsls++;
        else if (link.enabled)
            enabled++;
        else
            disabled++;
    }

    EV_INFO << "Link state check at t=" << simTime() << " (view version " << version << "): " << enabled
            << " ISLs enabled, " << disabled << " disabled, " << gsls << " GSLs; " << mismatches << " mismatches" << endl;

    emit(checkMismatchesSignal, mismatches);

    if (mismatches > 0 && checkFatal)
        throw cRuntimeError("Link state check: %ld mismatches between the view and the network (see the log)", mismatches);

    return mismatches;
}

void LinkStateService::finish()
{
    recordScalar("linkStateChecks", checks);
    recordScalar("linkStateMismatches", totalMismatches);
}
