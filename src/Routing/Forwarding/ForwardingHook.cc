// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "ForwardingHook.h"

#include "inet/common/InitStages.h"
#include "inet/common/ModuleAccess.h"
#include "inet/common/Protocol.h"
#include "inet/common/ProtocolTag_m.h"
#include "inet/common/Simsignals.h"
#include "inet/linklayer/common/InterfaceTag_m.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/ipv4/Ipv4Header_m.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6Header.h"
#include "inet/networklayer/ipv6/Ipv6RoutingTable.h"
#endif

Define_Module(ForwardingHook);

using namespace inet;

template<typename T>
static T *findAs(cModule *from, const char *parameter)
{
    const char *path = from->par(parameter).stringValue();
    T *found = dynamic_cast<T *>(from->findModuleByPath(path));

    if (!found)
        throw cRuntimeError("'%s' (%s) is not the module expected", path, parameter);

    return found;
}

ForwardingHook::~ForwardingHook()
{
    for (auto& entry : held)
        cancelAndDelete(entry.first);
}

int ForwardingHook::numInitStages() const
{
    return NUM_INIT_STAGES;
}

void ForwardingHook::initialize(int stage)
{
    if (stage != INITSTAGE_LAST)
        return;

    nodeModule = getContainingNode(this);

    for (const auto& name : cStringTokenizer(par("constellationGates").stringValue()).asVector())
        constellationGates.insert(name);

    netfilter = dynamic_cast<INetfilter *>(findModuleByPath(par("netfilterModule").stringValue()));

    if (!netfilter)
        throw cRuntimeError("%s: forwarding needs IPv6 (hasIpv6 = true): no Ipv6 at '%s' (netfilterModule)",
                            nodeModule->getFullPath().c_str(), par("netfilterModule").stringValue());

    view = findAs<IGlobalLinkView>(this, "linkStateModule");
    plan = findAs<IAddressPlan>(this, "addressingModule");
    neighbours = findAs<INeighbourView>(this, "neighbourViewModule");
    protocol = findAs<IForwardingProtocol>(this, "protocolModule");
    carrier = findAs<IHeaderCarrier>(this, "carrierModule");

#ifdef INET_WITH_IPv6
    routingTable = L3AddressResolver().findIpv6RoutingTableOf(nodeModule);
#endif

    packetDroppedSignal = registerSignal("packetDropped");
    headerBytesSignal = registerSignal("headerBytes");

    netfilter->registerHook(par("priority").intValue(), this);

    // IPv4 in IPv6 for the sites' IPv4 traffic
    encapsulateIpv4 = par("encapsulateIpv4");
    outerHopLimit = (short)par("outerHopLimit").intValue();

    if (encapsulateIpv4)
    {
        netfilter4 = dynamic_cast<INetfilter *>(findModuleByPath(par("ipv4NetfilterModule").stringValue()));

        if (!netfilter4)
            throw cRuntimeError("%s: encapsulateIpv4 needs IPv4: no Ipv4 at '%s' (ipv4NetfilterModule)",
                                nodeModule->getFullPath().c_str(), par("ipv4NetfilterModule").stringValue());

        ipv4Hook.owner = this;
        netfilter4->registerHook(par("priority").intValue(), &ipv4Hook);
    }
}

void ForwardingHook::start()
{
    started = true;

    node = view->findNode(nodeModule);

    if (node < 0)
        throw cRuntimeError("%s is not a node of the link state view", nodeModule->getFullPath().c_str());

    // the interfaces behind the constellation's gates (constellationGates:
    // the GSLs gslg[])
    IInterfaceTable *interfaces = view->getNode(node).interfaces;

    for (int i = 0; i < interfaces->getNumInterfaces(); i++)
    {
        NetworkInterface *ie = interfaces->getInterface(i);

        if (ie->getNodeOutputGateId() >= 0 && constellationGates.count(nodeModule->gate(ie->getNodeOutputGateId())->getBaseName()))
            constellationInterfaces.insert(ie->getInterfaceId());
    }
}

int ForwardingHook::terminalOf(const Ipv6Address& address) const
{
    const cModule *terminal = plan->findTerminal(address);

    return terminal ? view->findNode(terminal) : -1;
}

int ForwardingHook::terminalOf(const Ipv4Address& address) const
{
    const cModule *terminal = plan->findTerminal(address);

    return terminal ? view->findNode(terminal) : -1;
}

INetfilter::IHook::Result ForwardingHook::handle(Packet *packet, bool localOut)
{
#ifdef INET_WITH_IPv6
    Enter_Method_Silent();

    if (!started)
        start();

    // likewise for a datagram fed back into Ipv6 (see handleIpv4)
    if (!localOut)
        packet->removeTagIfPresent<DispatchProtocolReq>();

    auto header = packet->peekAtFront<Ipv6Header>();
    Ipv6Address destination = header->getDestAddress();

    // neighbour discovery and other link traffic: not ours
    if (destination.isMulticast() || destination.isLinkLocal() || header->getSrcAddress().isLinkLocal())
        return ACCEPT;

    const NodeInfo& self = view->getNode(node);
    int destinationTerminal = terminalOf(destination);

    int arrival = -1;

    if (!localOut)
    {
        auto indication = packet->findTag<InterfaceInd>();
        arrival = indication ? indication->getInterfaceId() : -1;
    }

    bool overGsl = arrival >= 0 && constellationInterfaces.count(arrival) > 0;

    ForwardingContext context;
    context.node = node;
    context.self = &self;
    context.now = simTime();
    context.arrivalInterfaceId = arrival;
    context.destinationTerminal = destinationTerminal;
    context.neighbours = neighbours;
    context.view = view;
    context.plan = plan;
    context.carrier = carrier;

    if (self.isSatellite())
    {
        // the satellite's own packets and those for it: by the routing table
        if (localOut || routingTable->isLocalAddress(destination))
            return ACCEPT;

        context.stage = ForwardingStage::TRANSIT;
    }
    else if (destinationTerminal == node)
    {
        // for this terminal or its site: leaving the constellation, or local
        if (!overGsl)
            return ACCEPT;

        context.stage = ForwardingStage::EGRESS;
    }
    else if (localOut || !overGsl)
    {
        // from this terminal or its site into the constellation
        if (destinationTerminal < 0)
            return ACCEPT;

        context.stage = ForwardingStage::INGRESS;
    }
    else
    {
        // from the constellation for another terminal: relayed by routers only
        if (self.mode != "router")
            return drop(packet, "transit at a terminal in mode endpoint");

        context.stage = ForwardingStage::TRANSIT;
    }

    context.sourceTerminal = context.stage == ForwardingStage::INGRESS ? node : terminalOf(header->getSrcAddress());

    stageCounts[(int)context.stage]++;

    ForwardingDecision decision = protocol->forward(packet, context);

    // the routing header never leaves the constellation
    if (context.stage == ForwardingStage::EGRESS && decision.action != ForwardingDecision::DROP)
    {
        carrier->remove(packet);

        // the end of an IPv4-in-IPv6 tunnel: the inner IPv4 datagram goes on,
        // the outer one ends here (no loss, so no packetDropped)
        if (encapsulateIpv4 && packet->peekAtFront<Ipv6Header>()->getProtocolId() == IP_PROT_IP
            && destination == plan->getRouterAddress6(nodeModule))
        {
            decapsulate(packet);
            return DROP;
        }
    }

    if (context.stage == ForwardingStage::INGRESS)
    {
        RoutingSegments segments;

        if (carrier->peek(packet, segments))
            emit(headerBytesSignal, (long)carrier->getLength(segments).get());
    }

    if (decision.action == ForwardingDecision::USE_ROUTING_TABLE && !localOut)
        packet->removeTagIfPresent<InterfaceReq>();

    return carryOut(packet, decision);
#else
    return ACCEPT;
#endif
}

INetfilter::IHook::Result ForwardingHook::carryOut(Packet *packet, const ForwardingDecision& decision)
{
    switch (decision.action)
    {
        case ForwardingDecision::USE_ROUTING_TABLE:
            byRoutingTable++;
            break;

        case ForwardingDecision::SEND:
            if (decision.interfaceIds.empty())
                throw cRuntimeError("SEND without an interface");

            packet->addTagIfAbsent<InterfaceReq>()->setInterfaceId(decision.interfaceIds[0]);
            sent++;
            break;

        case ForwardingDecision::REPLICATE:
            throw cRuntimeError("REPLICATE is not implemented yet");

        case ForwardingDecision::DROP:
            return drop(packet, decision.dropReason ? decision.dropReason : "dropped by the protocol");
    }

    if (decision.processingDelay > SIMTIME_ZERO)
    {
        auto *timer = new cMessage("reinject");
        held[timer] = packet;
        scheduleAfter(decision.processingDelay, timer);

        return QUEUE;
    }

    return ACCEPT;
}

INetfilter::IHook::Result ForwardingHook::drop(Packet *packet, const char *reason)
{
    drops[reason]++;

    // Ipv6 deletes a datagram a hook drops without a signal of its own
    PacketDropDetails details;
    details.setReason(OTHER_PACKET_DROP);

    dropReason = reason;
    emit(packetDroppedSignal, packet, &details);
    dropReason = nullptr;

    return DROP;
}

INetfilter::IHook::Result ForwardingIpv4Hook::datagramPreRoutingHook(Packet *datagram)
{
    return owner->handleIpv4(datagram);
}

INetfilter::IHook::Result ForwardingHook::handleIpv4(Packet *packet)
{
    Enter_Method_Silent();

    if (!started)
        start();

    // a datagram fed back by feedBack() still carries the dispatch request
    // that brought it here (an indication, upwards); Ipv4 and Arp later set
    // only its protocol when sending it on, so it would travel up again into
    // the Ethernet layer's receiving side: it has done its job here
    packet->removeTagIfPresent<DispatchProtocolReq>();

    // terminals only, IPv4 from their site only: over a GSL (the other end
    // of a tunnel, or IPv4 by the tables) or originated here, by the tables
    if (view->getNode(node).isSatellite())
        return ACCEPT;

    auto indication = packet->findTag<InterfaceInd>();
    int arrival = indication ? indication->getInterfaceId() : -1;

    if (arrival < 0 || constellationInterfaces.count(arrival) > 0)
        return ACCEPT;

    Ipv4Address destination = packet->peekAtFront<Ipv4Header>()->getDestAddress();

    if (destination.isMulticast() || destination.isLimitedBroadcastAddress())
        return ACCEPT;

    int destinationTerminal = terminalOf(destination);

    if (destinationTerminal < 0 || destinationTerminal == node)
        return ACCEPT;

#ifdef INET_WITH_IPv6
    // a copy (same tree id) with the outer header from this terminal to the
    // destination's, fed back as if it had arrived on the same interface:
    // its Ipv6 and this hook's ingress take it from there; the original ends
    auto outer = makeShared<Ipv6Header>();
    outer->setSrcAddress(plan->getRouterAddress6(nodeModule));
    outer->setDestAddress(plan->getRouterAddress6(view->getNode(destinationTerminal).module));
    outer->setProtocolId(IP_PROT_IP);
    outer->setHopLimit(outerHopLimit);
    outer->setTrafficClass(0);
    outer->setFlowLabel(0);

    Packet *encapsulatedPacket = packet->dup();
    outer->setPayloadLength(B(encapsulatedPacket->getByteLength()));
    encapsulatedPacket->insertAtFront(outer);

    feedBack(encapsulatedPacket, &Protocol::ipv6);
    encapsulated++;

    return DROP;
#else
    return ACCEPT;
#endif
}

void ForwardingHook::decapsulate(Packet *packet)
{
#ifdef INET_WITH_IPv6
    // a copy (same tree id) without the outer header, fed back as if it had
    // arrived on the same GSL: its Ipv4 forwards it into the site
    Packet *inner = packet->dup();
    inner->removeAtFront<Ipv6Header>();

    feedBack(inner, &Protocol::ipv4);
    decapsulated++;
#endif
}

void ForwardingHook::feedBack(Packet *packet, const Protocol *protocol)
{
    // into the node's network-layer dispatcher (nl), up to the given network
    // protocol (as probe P8g did through li), tagged as a datagram just
    // received on its arrival interface and nothing else: a copy keeps every
    // tag of the original, e.g. the interface request a satellite put on the
    // outer datagram before sending it here, which this node's Ipv4 would
    // take for its own and send the inner datagram out of the wrong interface
    auto indication = packet->findTag<InterfaceInd>();
    int arrival = indication ? indication->getInterfaceId() : -1;

    packet->clearTags();

    if (arrival >= 0)
        packet->addTag<InterfaceInd>()->setInterfaceId(arrival);

    packet->addTag<PacketProtocolTag>()->setProtocol(protocol);

    auto dispatch = packet->addTag<DispatchProtocolReq>();
    dispatch->setProtocol(protocol);
    dispatch->setServicePrimitive(SP_INDICATION);

    send(packet, "lowerOut");
}

void ForwardingHook::handleMessage(cMessage *msg)
{
    auto it = held.find(msg);

    if (it == held.end())
        throw cRuntimeError("Unexpected message %s", msg->getName());

    const Packet *packet = it->second;

    held.erase(it);
    delete msg;

    netfilter->reinjectQueuedDatagram(packet);
}

void ForwardingHook::finish()
{
    recordScalar("ingress", stageCounts[(int)ForwardingStage::INGRESS]);
    recordScalar("transit", stageCounts[(int)ForwardingStage::TRANSIT]);
    recordScalar("egress", stageCounts[(int)ForwardingStage::EGRESS]);
    recordScalar("sent", sent);
    recordScalar("byRoutingTable", byRoutingTable);

    if (encapsulateIpv4)
    {
        recordScalar("encapsulated", encapsulated);
        recordScalar("decapsulated", decapsulated);
    }

    for (const auto& entry : drops)
        recordScalar(("dropped: " + entry.first).c_str(), entry.second);
}
