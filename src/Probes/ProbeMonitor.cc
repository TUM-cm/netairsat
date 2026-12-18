// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "ProbeMonitor.h"

#include <sstream>

#include "inet/common/INETDefs.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/contract/IRoute.h"
#include "inet/networklayer/ipv4/IIpv4RoutingTable.h"
#include "inet/networklayer/ipv4/Ipv4InterfaceData.h"
#include "inet/networklayer/ipv4/Ipv4Route.h"
#include "inet/queueing/contract/IPacketQueue.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6InterfaceData.h"
#include "inet/networklayer/ipv6/Ipv6Route.h"
#include "inet/networklayer/ipv6/Ipv6RoutingTable.h"
#endif

Define_Module(ProbeMonitor);

using namespace inet;

ProbeMonitor::~ProbeMonitor()
{
    for (auto& entry : actionTimers)
        cancelAndDelete(entry.first);

    for (auto& entry : watchTimers)
        cancelAndDelete(entry.first);

    // every subscription is at the network module (see initialize())
    if (getSimulation()->getSystemModule())
        for (auto& subscription : subscriptions)
            if (subscription.first->isSubscribed(subscription.second, this))
                subscription.first->unsubscribe(subscription.second, this);
}

void ProbeMonitor::initialize()
{
    log.open(this, par("logFile").stringValue(), true);

    logLimit = par("logLimit").intValue();
    flowPacket = par("flowPacket").stdstringValue();
    countPatterns = cStringTokenizer(par("countPackets").stringValue()).asVector();

    cModule *network = getSimulation()->getSystemModule();

    packetDroppedSignal = registerSignal("packetDropped");
    interfaceStateChangedSignal = registerSignal("interfaceStateChanged");
    packetSentSignal = registerSignal("packetSent");
    packetReceivedSignal = registerSignal("packetReceived");

    subscribeTo(network, packetDroppedSignal);
    subscribeTo(network, interfaceStateChangedSignal);

    for (const auto& name : cStringTokenizer(par("countSignals").stringValue()).asVector())
    {
        simsignal_t signal = registerSignal(name.c_str());
        countSignalIds.insert(signal);
        subscribeTo(network, signal);
    }

    // all subscriptions are at the network module, which outlives this one
    // (the applications may be deleted first); the sources are filtered
    if (*par("senderApp").stringValue())
        senderApp = findModule(par("senderApp").stdstringValue());

    if (*par("receiverApp").stringValue())
        receiverApp = findModule(par("receiverApp").stdstringValue());

    if (senderApp)
        subscribeTo(network, packetSentSignal);

    if (receiverApp)
        subscribeTo(network, packetReceivedSignal);

    parseScript(par("script").stringValue());

    log.line("probe run of config " + std::string(getEnvir()->getConfigEx()->getActiveConfigName())
             + ", " + std::to_string(actions.size()) + " script actions");
}

void ProbeMonitor::subscribeTo(cComponent *component, simsignal_t signal)
{
    component->subscribe(signal, this);
    subscriptions.push_back({component, signal});
}

void ProbeMonitor::parseScript(const char *script)
{
    std::string text = script;

    for (char& c : text)
        if (c == ';')
            c = '\n';

    std::istringstream lines(text);
    std::string line;

    while (std::getline(lines, line))
    {
        std::vector<std::string> tokens = cStringTokenizer(line.c_str()).asVector();

        if (tokens.empty() || tokens[0][0] == '#')
            continue;

        if (tokens.size() < 2)
            throw cRuntimeError("Script line '%s': expected '<time> <action> ...'", line.c_str());

        Action action;
        action.time = SimTime::parse(tokens[0].c_str());
        action.args.assign(tokens.begin() + 1, tokens.end());
        action.text = line;

        // same-time actions are executed in the order of the script (events
        // with equal time and priority are delivered in insertion order)
        auto *timer = new cMessage("probeAction");
        actionTimers[timer] = actions.size();
        actions.push_back(action);
        scheduleAt(action.time, timer);
    }
}

void ProbeMonitor::handleMessage(cMessage *msg)
{
    auto action = actionTimers.find(msg);

    if (action != actionTimers.end())
    {
        size_t index = action->second;
        actionTimers.erase(action);
        delete msg;

        execute(actions[index]);
        return;
    }

    auto watch = watchTimers.find(msg);

    if (watch != watchTimers.end())
    {
        log.line("watch: " + interfaceState(watch->second.node, watch->second.interface));
        scheduleAfter(watch->second.interval, msg);
        return;
    }

    throw cRuntimeError("Unexpected message %s", msg->getName());
}

void ProbeMonitor::execute(const Action& action)
{
    const auto& a = action.args;
    const std::string& verb = a[0];

    auto need = [&](size_t n) {
        if (a.size() < n + 1)
            throw cRuntimeError("Script line '%s': '%s' needs %d arguments", action.text.c_str(), verb.c_str(), (int)n);
    };

    log.line("action: " + action.text);

    if (verb == "connect")
    {
        need(4);
        connect(a[1], a[2], cValue::parseQuantity(a[3].c_str(), "bps"), SimTime::parse(a[4].c_str()));
    }
    else if (verb == "disconnect")
    {
        need(1);
        disconnect(a[1]);
    }
    else if (verb == "disable" || verb == "enable")
    {
        need(1);
        setDisabled(a[1], verb == "disable");
    }
    else if (verb == "route")
    {
        need(3);
        addRoutes(a[1], a[2], a[3]);
    }
    else if (verb == "route6")
    {
        need(3);
        addRoutes6(a[1], a[2], a[3]);
    }
    else if (verb == "address")
    {
        need(3);
        setAddress(a[1], a[2], a[3]);
    }
    else if (verb == "dump")
    {
        need(1);

        for (size_t i = 1; i < a.size(); i++)
            dump(a[i]);
    }
    else if (verb == "state")
    {
        need(2);
        log.line("state: " + interfaceState(a[1], a[2]));
    }
    else if (verb == "watch")
    {
        need(3);

        Watch watch;
        watch.node = a[1];
        watch.interface = a[2];
        watch.interval = SimTime::parse(a[3].c_str());

        if (watch.interval <= 0)
            throw cRuntimeError("Script line '%s': the interval must be positive", action.text.c_str());

        auto *timer = new cMessage("probeWatch");
        watchTimers[timer] = watch;
        scheduleAt(simTime(), timer);
    }
    else
        throw cRuntimeError("Script line '%s': unknown action '%s'", action.text.c_str(), verb.c_str());
}

cModule *ProbeMonitor::findModule(const std::string& path) const
{
    cModule *module = getSimulation()->getSystemModule()->findModuleByPath(("." + path).c_str());

    if (!module)
        throw cRuntimeError("No module '%s' in the network", path.c_str());

    return module;
}

cGate *ProbeMonitor::gateHalf(const std::string& spec, cGate::Type type) const
{
    size_t dot = spec.rfind('.');

    if (dot == std::string::npos)
        throw cRuntimeError("Gate '%s': expected '<module>.<gate>[<index>]'", spec.c_str());

    cModule *module = findModule(spec.substr(0, dot));
    std::string gate = spec.substr(dot + 1);
    int index = -1;

    size_t bracket = gate.find('[');

    if (bracket != std::string::npos)
    {
        index = atoi(gate.c_str() + bracket + 1);
        gate.erase(bracket);
    }

    if (module->gateType(gate.c_str()) == cGate::INOUT)
        gate += type == cGate::OUTPUT ? "$o" : "$i";

    return index < 0 ? module->gate(gate.c_str()) : module->gate(gate.c_str(), index);
}

void ProbeMonitor::connect(const std::string& a, const std::string& b, double datarate, simtime_t delay)
{
    cGate *aOut = gateHalf(a, cGate::OUTPUT);
    cGate *aIn = gateHalf(a, cGate::INPUT);
    cGate *bOut = gateHalf(b, cGate::OUTPUT);
    cGate *bIn = gateHalf(b, cGate::INPUT);

    if (aOut->isConnectedOutside() || bOut->isConnectedOutside())
        throw cRuntimeError("connect: %s or %s is already connected", a.c_str(), b.c_str());

    // as the GroundLinkController: at runtime connectTo() sets the channel up
    auto makeChannel = [&]() {
        auto *channel = cDatarateChannel::create("probe");
        channel->setDatarate(datarate);
        channel->setDelay(delay.dbl());
        return channel;
    };

    aOut->connectTo(bIn, makeChannel());
    bOut->connectTo(aIn, makeChannel());

    log.line("connected " + a + " <--> " + b);
}

void ProbeMonitor::disconnect(const std::string& a)
{
    cGate *aOut = gateHalf(a, cGate::OUTPUT);
    cGate *aIn = gateHalf(a, cGate::INPUT);

    cGate *peerOut = aIn->getPreviousGate();

    if (aOut->isConnectedOutside())
        aOut->disconnect();

    if (peerOut)
        peerOut->disconnect();

    log.line("disconnected " + a + " (both directions)");
}

void ProbeMonitor::setDisabled(const std::string& a, bool disabled)
{
    cGate *aOut = gateHalf(a, cGate::OUTPUT);
    cGate *aIn = gateHalf(a, cGate::INPUT);

    int changed = 0;

    for (cGate *out : {aOut, aIn->getPreviousGate()})
    {
        cChannel *channel = out ? out->getChannel() : nullptr;

        if (!channel)
            continue;

        channel->par("disabled").setBoolValue(disabled);
        changed++;
    }

    log.line(std::string(disabled ? "disabled " : "enabled ") + std::to_string(changed) + " channel(s) of " + a);
}

void ProbeMonitor::addRoutes(const std::string& nodePath, const std::string& destination, const std::string& interfaceName)
{
    cModule *node = findModule(nodePath);

    IIpv4RoutingTable *routingTable = L3AddressResolver().findIpv4RoutingTableOf(node);

    if (!routingTable)
        throw cRuntimeError("route: %s has no IPv4 routing table", nodePath.c_str());

    NetworkInterface *interface = L3AddressResolver().interfaceTableOf(node)->findInterfaceByName(interfaceName.c_str());

    if (!interface)
        throw cRuntimeError("route: %s has no interface %s", nodePath.c_str(), interfaceName.c_str());

    std::vector<std::pair<Ipv4Address, int>> prefixes;

    size_t slash = destination.find('/');

    if (slash != std::string::npos)
        prefixes.push_back({Ipv4Address(destination.substr(0, slash).c_str()), atoi(destination.c_str() + slash + 1)});
    else
    {
        // every IPv4 address of the destination node, as a host route
        IInterfaceTable *destinationInterfaces = L3AddressResolver().interfaceTableOf(findModule(destination));

        for (int i = 0; i < destinationInterfaces->getNumInterfaces(); i++)
        {
            NetworkInterface *ie = destinationInterfaces->getInterface(i);
            auto ipv4 = ie->findProtocolData<Ipv4InterfaceData>();

            if (ie->isLoopback() || !ipv4 || ipv4->getIPAddress().isUnspecified())
                continue;

            prefixes.push_back({ipv4->getIPAddress(), 32});
        }
    }

    if (prefixes.empty())
        log.line("route: no IPv4 address found for " + destination);

    for (const auto& prefix : prefixes)
    {
        auto *route = new Ipv4Route();
        route->setDestination(prefix.first);
        route->setNetmask(Ipv4Address::makeNetmask(prefix.second));
        route->setGateway(Ipv4Address::UNSPECIFIED_ADDRESS);
        route->setInterface(interface);
        route->setSourceType(IRoute::MANUAL);
        route->setMetric(1);

        routingTable->addRoute(route);

        log.line("route added at " + nodePath + ": " + prefix.first.str() + "/" + std::to_string(prefix.second)
                 + " via " + interfaceName + ", no gateway");
    }
}

void ProbeMonitor::setAddress(const std::string& nodePath, const std::string& interfaceName, const std::string& address)
{
    NetworkInterface *ie = L3AddressResolver().interfaceTableOf(findModule(nodePath))->findInterfaceByName(interfaceName.c_str());

    if (!ie)
        throw cRuntimeError("address: %s has no interface %s", nodePath.c_str(), interfaceName.c_str());

    size_t slash = address.find('/');

    if (slash == std::string::npos)
        throw cRuntimeError("address: expected '<a.b.c.d>/<length>', got '%s'", address.c_str());

    auto ipv4 = ie->getProtocolDataForUpdate<Ipv4InterfaceData>();
    ipv4->setIPAddress(Ipv4Address(address.substr(0, slash).c_str()));
    ipv4->setNetmask(Ipv4Address::makeNetmask(atoi(address.c_str() + slash + 1)));

    log.line("address set at " + nodePath + "." + interfaceName + ": " + address);
}

void ProbeMonitor::addRoutes6(const std::string& nodePath, const std::string& destination, const std::string& interfaceName)
{
#ifdef INET_WITH_IPv6
    cModule *node = findModule(nodePath);

    Ipv6RoutingTable *routingTable = L3AddressResolver().findIpv6RoutingTableOf(node);

    if (!routingTable)
        throw cRuntimeError("route6: %s has no IPv6 routing table (hasIpv6?)", nodePath.c_str());

    NetworkInterface *interface = L3AddressResolver().interfaceTableOf(node)->findInterfaceByName(interfaceName.c_str());

    if (!interface)
        throw cRuntimeError("route6: %s has no interface %s", nodePath.c_str(), interfaceName.c_str());

    std::vector<std::pair<Ipv6Address, int>> prefixes;

    size_t slash = destination.find('/');

    if (slash != std::string::npos)
        prefixes.push_back({Ipv6Address(destination.substr(0, slash).c_str()), atoi(destination.c_str() + slash + 1)});
    else
    {
        // every non-link-local IPv6 address of the destination node, as a host route
        IInterfaceTable *destinationInterfaces = L3AddressResolver().interfaceTableOf(findModule(destination));

        for (int i = 0; i < destinationInterfaces->getNumInterfaces(); i++)
        {
            NetworkInterface *ie = destinationInterfaces->getInterface(i);
            auto ipv6 = ie->findProtocolData<Ipv6InterfaceData>();

            if (ie->isLoopback() || !ipv6)
                continue;

            for (int j = 0; j < ipv6->getNumAddresses(); j++)
            {
                const Ipv6Address& address = ipv6->getAddress(j);

                if (!address.isUnspecified() && !address.isLinkLocal())
                    prefixes.push_back({address, 128});
            }
        }
    }

    if (prefixes.empty())
        log.line("route6: no IPv6 address found for " + destination);

    for (const auto& prefix : prefixes)
    {
        routingTable->addStaticRoute(prefix.first, prefix.second, interface->getInterfaceId(),
                                     Ipv6Address::UNSPECIFIED_ADDRESS, 1);

        log.line("route6 added at " + nodePath + ": " + prefix.first.str() + "/" + std::to_string(prefix.second)
                 + " via " + interfaceName + ", no next hop");
    }
#else
    throw cRuntimeError("route6: INET was built without IPv6");
#endif
}

std::string ProbeMonitor::interfaceState(const std::string& nodePath, const std::string& interfaceName) const
{
    cModule *node = findModule(nodePath);
    NetworkInterface *ie = L3AddressResolver().interfaceTableOf(node)->findInterfaceByName(interfaceName.c_str());

    if (!ie)
        return nodePath + "." + interfaceName + ": no such interface";

    std::ostringstream out;
    out << nodePath << "." << interfaceName << " up=" << ie->isUp() << " carrier=" << ie->hasCarrier();

    if (ie->getNodeOutputGateId() >= 0)
    {
        cGate *gate = node->gate(ie->getNodeOutputGateId());
        cChannel *channel = gate->getChannel();

        out << " link=" << (gate->isConnectedOutside() ? "connected" : "unconnected");

        if (channel)
            out << " channelDisabled=" << channel->par("disabled").boolValue();
    }

    for (cModule::SubmoduleIterator it(ie); !it.end(); ++it)
        if (auto queue = dynamic_cast<queueing::IPacketQueue *>(*it))
            out << " " << (*it)->getName() << "=" << queue->getNumPackets() << "pk";

    return out.str();
}

void ProbeMonitor::dump(const std::string& nodePath)
{
    cModule *node = findModule(nodePath);

    log.line("dump " + nodePath + " (" + node->getComponentType()->getFullName() + ")");

    IInterfaceTable *interfaces = L3AddressResolver().findInterfaceTableOf(node);

    if (interfaces)
    {
        for (int i = 0; i < interfaces->getNumInterfaces(); i++)
        {
            NetworkInterface *ie = interfaces->getInterface(i);

            std::ostringstream out;
            out << "  interface " << ie->getInterfaceName() << " id=" << ie->getInterfaceId()
                << " up=" << ie->isUp() << " carrier=" << ie->hasCarrier()
                << " pointToPoint=" << ie->isPointToPoint() << " mtu=" << ie->getMtu();

            if (auto ipv4 = ie->findProtocolData<Ipv4InterfaceData>())
                out << " ipv4=" << ipv4->getIPAddress().str() << "/" << ipv4->getNetmask().getNetmaskLength();
            else
                out << " ipv4=(no Ipv4InterfaceData)";

#ifdef INET_WITH_IPv6
            if (auto ipv6 = ie->findProtocolData<Ipv6InterfaceData>())
            {
                out << " ipv6=[";

                for (int j = 0; j < ipv6->getNumAddresses(); j++)
                    out << (j ? " " : "") << ipv6->getAddress(j).str();

                out << "]";
            }
#endif

            log.line(out.str());

            for (cModule::SubmoduleIterator it(ie); !it.end(); ++it)
            {
                cModule *submodule = *it;
                auto queue = dynamic_cast<queueing::IPacketQueue *>(submodule);

                if (!queue)
                    continue;

                std::ostringstream q;
                q << "    queue " << submodule->getFullName() << " (" << submodule->getComponentType()->getFullName()
                  << ") packets=" << queue->getNumPackets();

                for (int p = 0; p < submodule->getNumParams(); p++)
                    q << " " << submodule->par(p).getName() << "=" << submodule->par(p).str();

                log.line(q.str());
            }
        }
    }
    else
        log.line("  no interface table");

    if (IIpv4RoutingTable *routes = L3AddressResolver().findIpv4RoutingTableOf(node))
    {
        log.line("  IPv4 routes: " + std::to_string(routes->getNumRoutes()));

        for (int i = 0; i < routes->getNumRoutes(); i++)
            log.line("    " + routes->getRoute(i)->str());
    }

#ifdef INET_WITH_IPv6
    if (Ipv6RoutingTable *routes = L3AddressResolver().findIpv6RoutingTableOf(node))
    {
        log.line("  IPv6 routes: " + std::to_string(routes->getNumRoutes()));

        for (int i = 0; i < routes->getNumRoutes(); i++)
            log.line("    " + routes->getRoute(i)->str());
    }
#endif
}

bool ProbeMonitor::counted(const std::string& packetName) const
{
    for (const auto& pattern : countPatterns)
    {
        if (pattern == "*")
            return true;

        if (!pattern.empty() && pattern.back() == '*')
        {
            if (packetName.compare(0, pattern.size() - 1, pattern, 0, pattern.size() - 1) == 0)
                return true;
        }
        else if (packetName == pattern)
            return true;
    }

    return false;
}

void ProbeMonitor::receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details)
{
    if (signalID == packetDroppedSignal)
    {
        auto packet = dynamic_cast<cPacket *>(obj);
        std::string name = probes::baseName(packet ? packet->getName() : "");

        // the reason, read by reflection (PacketDropDetails' "reason" field)
        std::string reason = "(no details)";

        if (details)
        {
            cClassDescriptor *descriptor = details->getDescriptor();
            int field = descriptor ? descriptor->findField("reason") : -1;

            if (field >= 0)
                reason = descriptor->getFieldValueAsString(toAnyPtr(details), field, 0);
        }

        cModule *module = dynamic_cast<cModule *>(source);
        std::string where = module ? module->getFullPath() : source->getFullPath();

        drops[where + " reason=" + reason + " packet=" + name]++;

        if (name == flowPacket)
            flowDropped++;

        if (dropsLogged++ < logLimit)
            log.line("DROP at " + where + " reason=" + reason + " packet=" + (packet ? packet->getName() : "?"));
        else if (dropsLogged == logLimit + 1)
            log.line("(further drops only counted, see the summary)");

        return;
    }

    if (signalID == interfaceStateChangedSignal)
    {
        auto change = dynamic_cast<NetworkInterfaceChangeDetails *>(obj);
        NetworkInterface *ie = change ? change->getNetworkInterface() : dynamic_cast<NetworkInterface *>(source);

        if (ie)
        {
            cModule *node = probes::nodeOf(ie);
            log.line(std::string("interface state changed: ") + (node ? node->getFullName() : "?") + "." + ie->getInterfaceName()
                     + " up=" + std::to_string(ie->isUp()) + " carrier=" + std::to_string(ie->hasCarrier()));
        }

        return;
    }

    if (signalID == packetSentSignal && source == senderApp)
    {
        flowSent++;
        return;
    }

    if (signalID == packetReceivedSignal && source == receiverApp)
    {
        flowReceived++;
        return;
    }

    if (countSignalIds.count(signalID))
    {
        cMessage *message = nullptr;
        std::string from, to;

        if (auto sent = dynamic_cast<cChannel::MessageSentSignalValue *>(obj))
        {
            // emitted by a channel: count per link
            message = sent->getMessage();

            if (auto channel = dynamic_cast<cChannel *>(source))
            {
                cGate *sourceGate = channel->getSourceGate();
                cGate *nextGate = sourceGate ? sourceGate->getNextGate() : nullptr;
                cModule *a = sourceGate ? probes::nodeOf(sourceGate->getOwnerModule()) : nullptr;
                cModule *b = nextGate ? probes::nodeOf(nextGate->getOwnerModule()) : nullptr;

                from = a ? a->getFullName() : "?";
                to = b ? b->getFullName() : "?";
            }
        }
        else if ((message = dynamic_cast<cMessage *>(obj)) != nullptr)
        {
            cModule *module = dynamic_cast<cModule *>(source);
            cModule *node = module ? probes::nodeOf(module) : nullptr;
            from = node ? node->getFullName() : source->getFullPath();
            to = "-";
        }

        if (!message)
            return;

        std::string name = probes::baseName(message->getName());

        if (counted(name))
            counts[std::string(getSignalName(signalID)) + " " + from + " -> " + to + " " + name]++;
    }
}

void ProbeMonitor::finish()
{
    log.line("summary: messages per link and packet name (" + par("countSignals").stdstringValue() + ")");

    for (const auto& entry : counts)
        log.line("  " + entry.first + ": " + std::to_string(entry.second));

    log.line("summary: drops per module, reason and packet name");

    for (const auto& entry : drops)
        log.line("  " + entry.first + ": " + std::to_string(entry.second));

    if (senderApp || receiverApp)
    {
        long untraced = flowSent - flowReceived - flowDropped;

        log.line("summary: flow " + flowPacket + ": sent=" + std::to_string(flowSent)
                 + " received=" + std::to_string(flowReceived)
                 + " droppedWithReason=" + std::to_string(flowDropped)
                 + " lostWithoutTrace=" + std::to_string(untraced));

        recordScalar("flowSent", flowSent);
        recordScalar("flowReceived", flowReceived);
        recordScalar("flowDropped", flowDropped);
        recordScalar("flowLostWithoutTrace", untraced);
    }
}
