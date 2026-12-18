// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "Measurement.h"

#include "../Forwarding/IDropReasonSource.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

#include "inet/common/InitStages.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/ipv4/IIpv4RoutingTable.h"
#include "inet/networklayer/ipv4/Ipv4Header_m.h"
#include "inet/networklayer/ipv4/Ipv4InterfaceData.h"
#include "inet/networklayer/ipv4/Ipv4Route.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6Header_m.h"
#include "inet/networklayer/ipv6/Ipv6InterfaceData.h"
#include "inet/networklayer/ipv6/Ipv6RoutingTable.h"
#endif

Define_Module(Measurement);

using namespace inet;

// a packet's name without its sequence numbers, the kind of traffic it is,
// e.g. "UdpBasicAppData-12" -> "UdpBasicAppData", "ping3" -> "ping",
// "ping3-reply" -> "ping-reply"
static std::string baseName(const char *name)
{
    std::string s;

    for (const char *c = name ? name : ""; *c; c++)
        if (!isdigit((unsigned char)*c))
            s += *c;

    while (!s.empty() && s.back() == '-')
        s.pop_back();

    return s.empty() ? std::string("?") : s;
}

// --- the hooks: observe only ---

INetfilter::IHook::Result MeasurementHook::datagramPreRoutingHook(Packet *datagram)
{
    owner->arrived(node, datagram, ipv6);
    return ACCEPT;
}

INetfilter::IHook::Result MeasurementHook::datagramLocalInHook(Packet *datagram)
{
    owner->delivered(node, datagram);
    return ACCEPT;
}

INetfilter::IHook::Result MeasurementHook::datagramLocalOutHook(Packet *datagram)
{
    owner->originated(node, datagram, ipv6);
    return ACCEPT;
}

// --- the module ---

Measurement::~Measurement()
{
    cancelAndDelete(startTimer);

    // a hook unregisters itself from the netfilters it is still registered with
    for (auto hook : hooks)
        delete hook;

    for (auto& entry : flows)
    {
        delete entry.second.delayVector;
        delete entry.second.hopsVector;
    }

    cModule *network = getSimulation()->getSystemModule();

    if (network)
    {
        if (network->isSubscribed(packetDroppedSignal, this))
            network->unsubscribe(packetDroppedSignal, this);
        if (network->isSubscribed(linkChangedSignal, this))
            network->unsubscribe(linkChangedSignal, this);
    }
}

int Measurement::numInitStages() const
{
    return NUM_INIT_STAGES;
}

void Measurement::initialize(int stage)
{
    if (stage != INITSTAGE_LAST)
        return;

    handoverWindow = par("handoverWindow");
    inFlightWindow = par("inFlightWindow");
    recordDelays = par("recordDelays");
    recordHops = par("recordHops");
    listLimit = par("listLimit").intValue();

    packetDroppedSignal = registerSignal("packetDropped");
    linkChangedSignal = registerSignal("linkChanged");

    cModule *network = getSimulation()->getSystemModule();
    network->subscribe(packetDroppedSignal, this);
    network->subscribe(linkChangedSignal, this);

    // the link state view knows its nodes at the end of initialization: the
    // hooks are set up at t = 0, before any traffic
    startTimer = new cMessage("startMeasurement");
    scheduleAt(simTime(), startTimer);
}

void Measurement::handleMessage(cMessage *msg)
{
    if (msg == startTimer)
        start();
    else
        throw cRuntimeError("Unexpected message %s", msg->getName());
}

void Measurement::start()
{
    view = dynamic_cast<IGlobalLinkView *>(findModuleByPath(par("linkStateModule").stringValue()));
    plan = dynamic_cast<IAddressPlan *>(findModuleByPath(par("addressingModule").stringValue()));

    if (!view)
        throw cRuntimeError("'%s' is not a LinkStateService (linkStateModule)", par("linkStateModule").stringValue());
    if (!plan)
        throw cRuntimeError("'%s' is not an AddressPlan (addressingModule)", par("addressingModule").stringValue());

    if (*par("routingModule").stringValue())
        routing = dynamic_cast<IRoutingPaths *>(findModuleByPath(par("routingModule").stringValue()));

    // the nodes: the view's (satellites, terminals), then every other
    // network submodule with IPv4 (the hosts and routers of the sites)
    numViewNodes = view->getNumNodes();
    std::vector<cModule *> modules;

    for (int n = 0; n < numViewNodes; n++)
    {
        const NodeInfo& node = view->getNode(n);
        modules.push_back(node.module);

        if (node.isTerminal())
        {
            for (const auto& prefix : plan->getPrefixes(node.module))
                prefixes.push_back({prefix, n});
            for (const auto& prefix : plan->getPrefixes6(node.module))
                prefixes6.push_back({prefix, n});
        }
    }

    for (cModule::SubmoduleIterator it(getSimulation()->getSystemModule()); !it.end(); ++it)
    {
        cModule *module = *it;

        if (view->findNode(module) >= 0 || (!module->findModuleByPath(".ipv4.ip") && !module->findModuleByPath(".ipv6.ipv6")))
            continue;

        otherNodeIds[module] = numViewNodes + (int)otherNodes.size();
        otherNodes.push_back(module);
        modules.push_back(module);
    }

    for (int n = 0; n < (int)modules.size(); n++)
    {
        // the node's addresses, to find the receiving node of a datagram
        if (IInterfaceTable *interfaces = L3AddressResolver().findInterfaceTableOf(modules[n]))
        {
            for (int i = 0; i < interfaces->getNumInterfaces(); i++)
            {
                NetworkInterface *ie = interfaces->getInterface(i);
                auto ipv4 = ie->findProtocolData<Ipv4InterfaceData>();

                if (!ie->isLoopback() && ipv4 && !ipv4->getIPAddress().isUnspecified())
                    addressOwner.emplace(ipv4->getIPAddress().getInt(), n);

#ifdef INET_WITH_IPv6
                if (auto ipv6 = ie->findProtocolData<Ipv6InterfaceData>())
                {
                    for (int j = 0; !ie->isLoopback() && j < ipv6->getNumAddresses(); j++)
                    {
                        const Ipv6Address& address = ipv6->getAddress(j);

                        if (!address.isUnspecified() && !address.isLinkLocal())
                            addressOwner6.emplace(address, n);
                    }
                }
#endif
            }
        }

        // a hook per address family the node has
        for (bool ipv6 : {false, true})
        {
            auto netfilter = dynamic_cast<INetfilter *>(modules[n]->findModuleByPath(ipv6 ? ".ipv6.ipv6" : ".ipv4.ip"));

            if (!netfilter)
                continue;

            auto hook = new MeasurementHook();
            hook->owner = this;
            hook->node = n;
            hook->ipv6 = ipv6;
            netfilter->registerHook(par("hookPriority").intValue(), hook);
            hooks.push_back(hook);
        }
    }

    tables6.assign(modules.size(), nullptr);

#ifdef INET_WITH_IPv6
    // not on nodes with the forwarding framework: their protocol, not the
    // table, decides (and the framework signals its drops itself)
    for (size_t n = 0; n < modules.size(); n++)
        if (!modules[n]->getSubmodule("forwarder"))
            tables6[n] = L3AddressResolver().findIpv6RoutingTableOf(modules[n]);
#endif

    homeTerminals.assign(modules.size(), -1);

    for (int n = 0; n < numViewNodes; n++)
        if (isTerminal(n))
            homeTerminals[n] = n;

    for (const auto& entry : addressOwner)
        if (entry.second >= numViewNodes && homeTerminals[entry.second] < 0)
            homeTerminals[entry.second] = terminalOf(Ipv4Address(entry.first));

    for (const auto& entry : addressOwner6)
        if (entry.second >= numViewNodes && homeTerminals[entry.second] < 0)
            homeTerminals[entry.second] = terminalOf(entry.first);

    EV_INFO << "Measurement: " << hooks.size() << " hooks (IPv4 and IPv6) on " << modules.size() << " nodes ("
            << otherNodes.size() << " of them in sites), " << prefixes.size() << " IPv4 and " << prefixes6.size()
            << " IPv6 terminal prefixes, "
            << (routing ? "comparing with the control plane's paths" : "no control plane paths to compare with") << endl;
}

int Measurement::nodeIdOf(const cModule *module) const
{
    int node = view->findNode(module);

    if (node >= 0)
        return node;

    auto it = otherNodeIds.find(module);

    return it != otherNodeIds.end() ? it->second : -1;
}

// by the address plan's lookup: a scan of every terminal's prefixes per
// datagram is slow with thousands of aircraft
int Measurement::terminalOf(const Ipv4Address& address) const
{
    const cModule *terminal = plan->findTerminal(address);

    return terminal ? view->findNode(terminal) : -1;
}

int Measurement::terminalOf(const Ipv6Address& address) const
{
    const cModule *terminal = plan->findTerminal(address);

    return terminal ? view->findNode(terminal) : -1;
}

std::string Measurement::nodeName(int node) const
{
    if (node >= 0 && node < numViewNodes)
        return view->getNode(node).module->getFullName();

    if (node >= numViewNodes && node - numViewNodes < (int)otherNodes.size())
        return otherNodes[node - numViewNodes]->getFullName();

    return "?";
}

std::string Measurement::flowName(const FlowKey& key) const
{
    return nodeName(key.source) + "->" + nodeName(key.destination) + " " + key.kind;
}

Measurement::Flow& Measurement::flow(const Record& record)
{
    FlowKey key{record.source, record.destination, record.name};
    Flow& f = flows[key];

    if (!f.delayVector && recordDelays)
    {
        f.delayVector = new cOutVector(("oneWayDelay " + flowName(key)).c_str());
        f.delayVector->setUnit("s");
    }

    if (!f.hopsVector && recordHops)
        f.hopsVector = new cOutVector(("hops " + flowName(key)).c_str());

    return f;
}

void Measurement::originated(int node, Packet *packet, bool ipv6)
{
    Enter_Method_Silent();

    if (!view)
        return;

    // datagrams between two terminals' prefixes: from a terminal or the site
    // behind it to another terminal or the site behind that one. An application
    // that does not choose a source address (a ping request, UDP data, a TCP
    // SYN) leaves it unspecified here: IPv4 and IPv6 fill it in when they
    // route the datagram, after this hook; the source terminal is then the
    // node's own.
    int sourceTerminal = -1, destinationTerminal = -1, receiver = -1;

    if (!ipv6)
    {
        auto header = packet->peekAtFront<Ipv4Header>();
        sourceTerminal = header->getSrcAddress().isUnspecified() ? homeTerminals[node]
                                                                 : terminalOf(header->getSrcAddress());
        destinationTerminal = terminalOf(header->getDestAddress());

        auto owner = addressOwner.find(header->getDestAddress().getInt());
        receiver = owner != addressOwner.end() ? owner->second : -1;
    }
    else
    {
#ifdef INET_WITH_IPv6
        auto header = packet->peekAtFront<Ipv6Header>();
        sourceTerminal = header->getSrcAddress().isUnspecified() ? homeTerminals[node]
                                                                 : terminalOf(header->getSrcAddress());
        destinationTerminal = terminalOf(header->getDestAddress());

        auto owner = addressOwner6.find(header->getDestAddress());
        receiver = owner != addressOwner6.end() ? owner->second : -1;
#endif
    }

    if (sourceTerminal < 0 || destinationTerminal < 0 || sourceTerminal == destinationTerminal)
        return;

    Record record;
    record.source = node;
    record.destination = receiver >= 0 ? receiver : destinationTerminal;
    record.sourceTerminal = sourceTerminal;
    record.destinationTerminal = destinationTerminal;
    // the flows of the two families apart: "ping" (IPv4), "IPv6 ping"
    record.name = (ipv6 ? "IPv6 " : "") + baseName(packet->getName());
    record.sent = simTime();
    record.hops.push_back(node);
    record.lastHopTime = simTime();
    record.unroutable = ipv6 && unroutable6(node, packet);

    // the control plane's path across the constellation, terminal to terminal
    double delay = -1;

    if (routing && routing->getPath(sourceTerminal, destinationTerminal, record.intended, delay))
        record.intendedDelay = delay;

    flow(record).sent++;
    records[packet->getTreeId()] = record;
}

void Measurement::arrived(int node, Packet *packet, bool ipv6)
{
    Enter_Method_Silent();

    auto it = records.find(packet->getTreeId());

    if (it == records.end())
        return;

    // the same node again right away: a datagram fed back into the node in
    // the other family (IPv4 in IPv6 at the ends of a tunnel), not a hop
    if (it->second.hops.back() != node)
        it->second.hops.push_back(node);

    it->second.lastHopTime = simTime();
    it->second.unroutable = ipv6 && unroutable6(node, packet);
}

bool Measurement::unroutable6(int node, Packet *packet) const
{
#ifdef INET_WITH_IPv6
    Ipv6RoutingTable *routingTable = node >= 0 && node < (int)tables6.size() ? tables6[node] : nullptr;

    if (!routingTable)
        return false;

    // as Ipv6::routePacket decides: local delivery first, then the
    // destination cache, which never holds more than the table (the
    // installer purges it on every change, INET on every carrier loss),
    // then the longest prefix match
    const Ipv6Address& destination = packet->peekAtFront<Ipv6Header>()->getDestAddress();

    if (destination.isMulticast() || routingTable->isLocalAddress(destination))
        return false;

    return routingTable->doLongestPrefixMatch(destination) == nullptr;
#else
    return false;
#endif
}

std::string Measurement::placeOf(const Record& record, int node) const
{
    return node < 0 ? "elsewhere"
           : node == record.sourceTerminal ? "the source terminal"
           : node == record.destinationTerminal ? "the destination terminal"
           : isSatellite(node) ? "a satellite"
           : isTerminal(node) ? "another terminal"
           : "a site node";
}

void Measurement::delivered(int node, Packet *packet)
{
    Enter_Method_Silent();

    auto it = records.find(packet->getTreeId());

    if (it == records.end())
        return;

    const Record& record = it->second;
    Flow& f = flow(record);

    if (node != record.destination)
    {
        f.deliveredElsewhere++;
        records.erase(it);
        return;
    }

    simtime_t delay = simTime() - record.sent;

    f.delivered++;
    f.delay.collect(delay.dbl());
    f.hops.collect((double)record.hops.size() - 1);

    if (f.delayVector)
        f.delayVector->record(delay);

    if (f.hopsVector)
        f.hopsVector->record((double)record.hops.size() - 1);

    // the part across the constellation: from the source terminal to the
    // destination terminal (the whole path for traffic between terminals)
    std::vector<int> crossing;
    auto entry = std::find(record.hops.begin(), record.hops.end(), record.sourceTerminal);
    auto leave = entry != record.hops.end() ? std::find(entry, record.hops.end(), record.destinationTerminal) : record.hops.end();

    if (leave != record.hops.end())
        crossing.assign(entry, leave + 1);

    if (record.intended.empty())
        f.withoutIntendedPath++;
    else if (crossing == record.intended)
    {
        f.pathAsIntended++;
        f.delayExcess.collect(delay.dbl() - record.intendedDelay);
    }
    else
        f.pathNotAsIntended++;

    // over a terminal other than its two (only terminals in mode "router" may
    // relay); each relaying terminal counted once per datagram
    std::set<int> relays;

    for (int hop : record.hops)
        if (isTerminal(hop) && hop != record.sourceTerminal && hop != record.destinationTerminal)
            relays.insert(hop);

    if (!relays.empty())
    {
        f.throughOtherTerminal++;

        bool throughEndpoint = false;

        for (int relay : relays)
        {
            f.relays[relay]++;
            throughEndpoint |= view->getNode(relay).mode != "router";
        }

        if (throughEndpoint)
            f.throughEndpoint++;
    }

    records.erase(it);
}

void Measurement::receiveSignal(cComponent *source, simsignal_t signalID, cObject *obj, cObject *details)
{
    Enter_Method_Silent();

    if (signalID != packetDroppedSignal || !view)
        return;

    auto packet = dynamic_cast<cPacket *>(obj);

    if (!packet)
        return;

    auto it = records.find(packet->getTreeId());

    if (it == records.end())
        return;

    const Record& record = it->second;

    // the reason, read by reflection (PacketDropDetails' "reason" field)
    std::string reason = "unknown reason";

    if (details)
    {
        cClassDescriptor *descriptor = details->getDescriptor();
        int field = descriptor ? descriptor->findField("reason") : -1;

        if (field >= 0)
            reason = descriptor->getFieldValueAsString(toAnyPtr(details), field, 0);
    }

    // a drop of the forwarding framework: its protocol's reason, in words
    if (auto reasonSource = dynamic_cast<IDropReasonSource *>(source))
        if (reasonSource->getDropReason())
            reason = reasonSource->getDropReason();

    // the place: the source or destination terminal, a satellite, another
    // terminal, or a node of a site
    cModule *module = dynamic_cast<cModule *>(source);
    cModule *network = getSimulation()->getSystemModule();

    while (module && module->getParentModule() != network)
        module = module->getParentModule();

    int node = module ? nodeIdOf(module) : -1;

    Flow& f = flow(record);
    f.dropped++;
    f.drops[reason + " at " + placeOf(record, node)]++;

    records.erase(it);
}

void Measurement::receiveSignal(cComponent *source, simsignal_t signalID, intval_t value, cObject *details)
{
    Enter_Method_Silent();

    if (signalID != linkChangedSignal || !view)
        return;

    // emitted by a terminal's GroundLinkController
    cModule *module = dynamic_cast<cModule *>(source);
    cModule *network = getSimulation()->getSystemModule();

    while (module && module->getParentModule() != network)
        module = module->getParentModule();

    int node = module ? view->findNode(module) : -1;

    if (node >= 0)
        gslChanges[node].push_back(simTime());
}

bool Measurement::gslChangedWithin(int node, simtime_t from, simtime_t to) const
{
    auto it = gslChanges.find(node);

    if (it == gslChanges.end())
        return false;

    auto first = std::lower_bound(it->second.begin(), it->second.end(), from);

    return first != it->second.end() && *first <= to;
}

void Measurement::finish()
{
    simtime_t end = simTime();

    // the datagrams neither delivered nor dropped
    for (const auto& entry : records)
    {
        const Record& record = entry.second;
        Flow& f = flow(record);

        // an IPv6 datagram its last node had no route for: dropped there by
        // Ipv6, which emits no packetDropped (the reason as Ipv4 gives it)
        if (record.unroutable)
        {
            f.dropped++;
            f.drops["7 (NO_ROUTE_FOUND, IPv6, by the routing table) at " + placeOf(record, record.hops.back())]++;
            continue;
        }

        if (record.sent >= end - inFlightWindow)
        {
            f.inFlightAtEnd++;
            continue;
        }

        int last = record.hops.back();
        simtime_t from = record.lastHopTime;
        simtime_t to = record.lastHopTime + handoverWindow;

        if (gslChangedWithin(record.sourceTerminal, from, to) || gslChangedWithin(record.destinationTerminal, from, to)
            || (isTerminal(last) && gslChangedWithin(last, from, to)))
        {
            f.lostAtHandover++;
            continue;
        }

        f.lostWithoutTrace++;

        if ((int)lostList.size() < listLimit)
        {
            std::ostringstream out;
            out << record.name << " " << nodeName(record.source) << "->" << nodeName(record.destination)
                << " sent at " << record.sent << " s, last seen at " << nodeName(last) << " at "
                << record.lastHopTime << " s after " << record.hops.size() - 1 << " hops";
            lostList.push_back(out.str());
        }
    }

    for (auto& entry : flows)
    {
        Flow& f = entry.second;
        std::string prefix = "flow " + flowName(entry.first) + " ";

        recordScalar((prefix + "sent").c_str(), f.sent);
        recordScalar((prefix + "delivered").c_str(), f.delivered);
        recordScalar((prefix + "deliveredElsewhere").c_str(), f.deliveredElsewhere);
        recordScalar((prefix + "dropped").c_str(), f.dropped);
        recordScalar((prefix + "lostAtHandover").c_str(), f.lostAtHandover);
        recordScalar((prefix + "lostWithoutTrace").c_str(), f.lostWithoutTrace);
        recordScalar((prefix + "inFlightAtEnd").c_str(), f.inFlightAtEnd);
        recordScalar((prefix + "pathAsIntended").c_str(), f.pathAsIntended);
        recordScalar((prefix + "pathNotAsIntended").c_str(), f.pathNotAsIntended);
        recordScalar((prefix + "throughOtherTerminal").c_str(), f.throughOtherTerminal);
        recordScalar((prefix + "throughEndpoint").c_str(), f.throughEndpoint);
        recordScalar((prefix + "withoutIntendedPath").c_str(), f.withoutIntendedPath);

        for (const auto& drop : f.drops)
            recordScalar((prefix + "dropped " + drop.first).c_str(), drop.second);

        if (f.delay.getCount() > 0)
            f.delay.recordAs((prefix + "oneWayDelay").c_str(), "s");
        if (f.delayExcess.getCount() > 0)
            f.delayExcess.recordAs((prefix + "delayExcess").c_str(), "s");
        if (f.hops.getCount() > 0)
            f.hops.recordAs((prefix + "hops").c_str());
    }

    // over all flows, one set per run, for comparing runs
    Totals t = totals();

    recordScalar("total sent", t.sent);
    recordScalar("total delivered", t.delivered);
    recordScalar("total dropped", t.dropped);
    recordScalar("total lostAtHandover", t.lostAtHandover);
    recordScalar("total inFlightAtEnd", t.inFlightAtEnd);
    recordScalar("total lostWithoutTrace", t.lostWithoutTrace);
    recordScalar("total pathNotAsIntended", t.pathNotAsIntended);
    recordScalar("total throughOtherTerminal", t.throughOtherTerminal);

    if (t.delayCount > 0)
    {
        recordScalar("total meanDelay", t.delaySum / t.delayCount, "s");
        recordScalar("total maxDelay", t.delayMax, "s");
        recordScalar("total meanHops", t.hopsSum / t.delayCount);
    }

    if (t.excessCount > 0)
        recordScalar("total meanDelayExcess", t.excessSum / t.excessCount, "s");

    writeSummary(par("summaryFile").stringValue());
}

Measurement::Totals Measurement::totals() const
{
    Totals t;

    for (const auto& entry : flows)
    {
        const Flow& f = entry.second;

        t.sent += f.sent;
        t.delivered += f.delivered;
        t.dropped += f.dropped;
        t.lostAtHandover += f.lostAtHandover;
        t.inFlightAtEnd += f.inFlightAtEnd;
        t.lostWithoutTrace += f.lostWithoutTrace;
        t.pathAsIntended += f.pathAsIntended;
        t.pathNotAsIntended += f.pathNotAsIntended;
        t.throughOtherTerminal += f.throughOtherTerminal;

        if (f.delay.getCount() > 0)
        {
            t.delaySum += f.delay.getSum();
            t.delayMax = std::max(t.delayMax, f.delay.getMax());
            t.hopsSum += f.hops.getSum();
            t.delayCount += f.delay.getCount();
        }

        if (f.delayExcess.getCount() > 0)
        {
            t.excessSum += f.delayExcess.getSum();
            t.excessCount += f.delayExcess.getCount();
        }
    }

    return t;
}

void Measurement::writeSummary(const char *fileName)
{
    if (!fileName || !*fileName)
        return;

    std::filesystem::path parent = std::filesystem::path(fileName).parent_path();

    if (!parent.empty())
    {
        std::error_code ignored;
        std::filesystem::create_directories(parent, ignored);
    }

    std::ofstream out(fileName);

    if (!out.is_open())
        throw cRuntimeError("Cannot write the measurement summary '%s'", fileName);

    cConfigurationEx *config = getEnvir()->getConfigEx();

    out << "Measurement summary, " << config->getActiveConfigName() << " run " << config->getActiveRunNumber()
        << ", at t=" << simTime() << " s\n";

    const char *iterationVariables = config->getVariable("iterationvars");

    if (iterationVariables && *iterationVariables)
        out << "run: " << iterationVariables << "\n";

    // over all flows, to compare runs
    Totals t = totals();

    out << "total: sent " << t.sent << ", delivered " << t.delivered << " ("
        << std::fixed << std::setprecision(3) << (t.sent > 0 ? 100.0 * t.delivered / t.sent : 0.0) << "%)"
        << ", dropped " << t.dropped << ", lost at handovers " << t.lostAtHandover << ", in flight "
        << t.inFlightAtEnd << ", lost without a trace " << t.lostWithoutTrace << "\n";

    if (t.delayCount > 0)
        out << std::setprecision(2) << "total: one-way delay mean " << t.delaySum / t.delayCount * 1e3 << " ms, max "
            << t.delayMax * 1e3 << " ms, hops mean " << t.hopsSum / t.delayCount << "; paths not as intended "
            << t.pathNotAsIntended << ", through another terminal " << t.throughOtherTerminal
            << std::setprecision(3) << ", delay above the intended path's "
            << (t.excessCount > 0 ? t.excessSum / t.excessCount * 1e3 : 0.0) << " ms\n";

    out << "\n" << std::defaultfloat;

    for (auto& entry : flows)
    {
        Flow& f = entry.second;
        long accounted = f.delivered + f.deliveredElsewhere + f.dropped + f.lostAtHandover + f.inFlightAtEnd;

        out << "flow " << nodeName(entry.first.source) << " -> " << nodeName(entry.first.destination)
            << " (" << entry.first.kind << ")\n";
        out << "  sent " << f.sent << ", delivered " << f.delivered;

        if (f.deliveredElsewhere)
            out << ", delivered elsewhere " << f.deliveredElsewhere;

        out << ", dropped with a reason " << f.dropped << ", lost at handovers " << f.lostAtHandover
            << ", in flight at the end " << f.inFlightAtEnd << ", lost without a trace " << f.lostWithoutTrace
            << (accounted + f.lostWithoutTrace == f.sent ? "" : "  (counts do not add up!)") << "\n";

        for (const auto& drop : f.drops)
            out << "    dropped: " << drop.first << ": " << drop.second << "\n";

        if (f.delay.getCount() > 0)
            out << std::fixed << std::setprecision(2)
                << "  one-way delay " << f.delay.getMin() * 1e3 << " / " << f.delay.getMean() * 1e3 << " / "
                << f.delay.getMax() * 1e3 << " ms (min / mean / max), hops " << std::setprecision(1)
                << f.hops.getMin() << " / " << f.hops.getMean() << " / " << f.hops.getMax() << "\n";

        out << "  path as the control plane intended " << f.pathAsIntended << ", not as intended "
            << f.pathNotAsIntended << ", without an intended path " << f.withoutIntendedPath << "\n";

        if (f.throughOtherTerminal)
        {
            out << "  delivered through a terminal other than its two: " << f.throughOtherTerminal << " (";

            for (auto it = f.relays.begin(); it != f.relays.end(); ++it)
                out << (it == f.relays.begin() ? "" : ", ") << nodeName(it->first) << " " << it->second;

            out << ")";

            if (f.throughEndpoint)
                out << ", through a terminal in mode \"endpoint\": " << f.throughEndpoint << " (must be 0!)";

            out << "\n";
        }

        if (f.delayExcess.getCount() > 0)
            out << std::fixed << std::setprecision(3)
                << "  delay above the intended path's propagation delay " << f.delayExcess.getMin() * 1e3 << " / "
                << f.delayExcess.getMean() * 1e3 << " / " << f.delayExcess.getMax() * 1e3 << " ms\n";

        out << "\n";
    }

    if (!lostList.empty())
    {
        out << "lost without a trace (first " << lostList.size() << "):\n";

        for (const auto& line : lostList)
            out << "  " << line << "\n";
    }

    // the sites' routing tables: no route into another terminal's prefix (the
    // station is their gateway; the constellation's routes stay out of them)
    for (cModule *module : otherNodes)
    {
        IIpv4RoutingTable *routes = L3AddressResolver().findIpv4RoutingTableOf(module);

        if (!routes)
            continue;

        // the terminal whose prefix the node's own addresses are in
        int home = homeTerminals[nodeIdOf(module)];
        int foreign = 0;

        for (int i = 0; i < routes->getNumRoutes(); i++)
        {
            Ipv4Route *route = routes->getRoute(i);
            int owner = route->getNetmask().getNetmaskLength() > 0 ? terminalOf(route->getDestination()) : -1;

            if (owner >= 0 && owner != home)
                foreign++;
        }

        out << "site node " << module->getFullName() << " (behind " << nodeName(home) << "): "
            << routes->getNumRoutes() << " IPv4 routes, " << foreign << " into other terminals' prefixes\n";
    }
}
