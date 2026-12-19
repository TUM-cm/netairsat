// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "ProbeHook.h"

#include <sstream>

#include "inet/common/InitStages.h"
#include "inet/common/Protocol.h"
#include "inet/common/ProtocolTag_m.h"
#include "inet/linklayer/common/InterfaceTag_m.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/ipv4/Ipv4Header_m.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6ExtensionHeaders_m.h"
#include "inet/networklayer/ipv6/Ipv6Header.h"
#endif

Define_Module(ProbeHook);

using namespace inet;

#ifdef INET_WITH_IPv6
// the next header values of the IPv6 extension headers (Ipv6ExtensionHeaders.msg)
static bool isExtensionHeader(IpProtocolId protocol)
{
    switch (protocol)
    {
        case IP_PROT_IPv6EXT_HOP:
        case IP_PROT_IPv6EXT_ROUTING:
        case IP_PROT_IPv6EXT_FRAGMENT:
        case IP_PROT_IPv6EXT_DEST:
        case IP_PROT_IPv6EXT_AUTH:
        case IP_PROT_IPv6EXT_ESP:
            return true;
        default:
            return false;
    }
}
#endif

ProbeHook::~ProbeHook()
{
    for (auto& entry : held)
        cancelAndDelete(entry.first);
}

int ProbeHook::numInitStages() const
{
    return NUM_INIT_STAGES;
}

void ProbeHook::initialize(int stage)
{
    // after the network protocols and the configurators
    if (stage != INITSTAGE_LAST)
        return;

    log.open(this, par("logFile").stringValue(), false);

    family = par("family").stdstringValue();
    hookPoint = par("hookPoint").stdstringValue();
    action = par("action").stdstringValue();
    holdTime = par("holdTime");
    logLimit = par("logLimit").intValue();

    if (family != "ipv4" && family != "ipv6")
        throw cRuntimeError("family must be \"ipv4\" or \"ipv6\"");

#ifndef INET_WITH_IPv6
    if (family == "ipv6")
        throw cRuntimeError("INET was built without IPv6");
#endif

    node = getParentModule();
    interfaces = L3AddressResolver().interfaceTableOf(node);

    std::string netfilterPath = par("netfilterModule").stdstringValue();

    if (netfilterPath.empty())
        netfilterPath = family == "ipv4" ? "^.ipv4.ip" : "^.ipv6.ipv6";

    cModule *netfilterModule = findModuleByPath(netfilterPath.c_str());
    netfilter = dynamic_cast<INetfilter *>(netfilterModule);

    if (!netfilter)
        throw cRuntimeError("'%s' is not a module implementing INetfilter (netfilterModule)", netfilterPath.c_str());

    cModule *destination = getSimulation()->getSystemModule()->findModuleByPath(
        ("." + par("matchDestination").stdstringValue()).c_str());

    if (!destination)
        throw cRuntimeError("No destination node '%s' (matchDestination)", par("matchDestination").stringValue());

    destinationInterfaces = L3AddressResolver().interfaceTableOf(destination);

    // the interface towards each target neighbour: the one whose link ends
    // at that neighbour
    targetNames = cStringTokenizer(par("targets").stringValue()).asVector();

    for (const auto& target : targetNames)
    {
        int found = -1;

        for (int i = 0; i < interfaces->getNumInterfaces() && found < 0; i++)
        {
            NetworkInterface *ie = interfaces->getInterface(i);

            if (ie->getNodeOutputGateId() < 0)
                continue;

            cGate *end = node->gate(ie->getNodeOutputGateId())->getPathEndGate();
            cModule *peer = end ? probes::nodeOf(end->getOwnerModule()) : nullptr;

            if (peer && peer != node && target == peer->getFullName())
                found = ie->getInterfaceId();
        }

        if (found < 0)
            throw cRuntimeError("%s has no link to target '%s'", node->getFullName(), target.c_str());

        targetInterfaces.push_back(found);
    }

    if ((action == "redirect" || action == "replicate") && targetInterfaces.empty())
        throw cRuntimeError("action %s needs targets", action.c_str());

    if ((action == "insertHeader" || action == "updateHeader" || action == "removeHeader") && family != "ipv6")
        throw cRuntimeError("action %s is IPv6 only", action.c_str());

    netfilter->registerHook(par("priority").intValue(), this);

    std::string targetText;

    for (size_t i = 0; i < targetNames.size(); i++)
        targetText += " " + targetNames[i] + "=" + interfaceName(targetInterfaces[i]);

    note("registered as " + family + " " + hookPoint + " hook of " + netfilterPath + ", priority "
         + std::to_string(par("priority").intValue()) + ", action " + action + ", destination "
         + par("matchDestination").stdstringValue() + (targetText.empty() ? "" : ", targets" + targetText));
}

void ProbeHook::note(const std::string& text)
{
    log.line(text);
}

std::string ProbeHook::interfaceName(int interfaceId) const
{
    NetworkInterface *ie = interfaceId >= 0 ? interfaces->getInterfaceById(interfaceId) : nullptr;

    return ie ? ie->getInterfaceName() : std::string("-");
}

bool ProbeHook::matches(const Packet *packet) const
{
    L3Address destination;

    if (family == "ipv4")
        destination = packet->peekAtFront<Ipv4Header>()->getDestAddress();
#ifdef INET_WITH_IPv6
    else
        destination = packet->peekAtFront<Ipv6Header>()->getDestAddress();
#endif

    return destinationInterfaces->isLocalAddress(destination);
}

int ProbeHook::requestedInterface(const Packet *packet) const
{
    auto request = packet->findTag<InterfaceReq>();

    return request ? request->getInterfaceId() : -1;
}

void ProbeHook::requestInterface(Packet *packet, int interfaceId)
{
    packet->addTagIfAbsent<InterfaceReq>()->setInterfaceId(interfaceId);
}

std::string ProbeHook::describe(const Packet *packet) const
{
    std::ostringstream out;
    out << packet->getName() << " " << packet->getByteLength() << "B";

    if (family == "ipv4")
    {
        auto header = packet->peekAtFront<Ipv4Header>();
        out << " ipv4 " << header->getSrcAddress().str() << " -> " << header->getDestAddress().str()
            << " ttl=" << (int)header->getTimeToLive() << " header=" << header->getChunkLength();
    }
#ifdef INET_WITH_IPv6
    else
    {
        // INET 4.7: the extension headers are chunks of their own after the
        // base header, chained by their next header fields
        auto header = packet->peekAtFront<Ipv6Header>();
        out << " ipv6 " << header->getSrcAddress().str() << " -> " << header->getDestAddress().str()
            << " hopLimit=" << (int)header->getHopLimit() << " header=" << header->getChunkLength()
            << " payloadLength=" << header->getPayloadLength() << " next=" << (int)header->getProtocolId();

        b offset = header->getChunkLength();
        IpProtocolId next = header->getProtocolId();

        for (int i = 0; i < 8 && isExtensionHeader(next); i++)
        {
            auto extension = packet->peekDataAt<Ipv6ExtensionHeader>(offset);
            out << " [" << extension->getClassName() << " " << extension->getChunkLength()
                << " next=" << (int)extension->getNextHeaderProtocol();

            if (auto routing = dynamicPtrCast<const Ipv6RoutingHeader>(extension))
            {
                out << " type=" << (int)routing->getRoutingType() << " segmentsLeft=" << (int)routing->getSegmentsLeft();

                for (size_t j = 0; j < routing->getAddressArraySize(); j++)
                    out << " " << routing->getAddress(j).str();
            }

            out << "]";

            offset += extension->getChunkLength();
            next = extension->getNextHeaderProtocol();
        }
    }
#endif

    out << " interfaceReq=" << interfaceName(requestedInterface(packet));

    return out.str();
}

INetfilter::IHook::Result ProbeHook::handle(Packet *packet, const char *point)
{
    if (hookPoint != point)
        return ACCEPT;

    Enter_Method_Silent();

    if (!matches(packet))
        return ACCEPT;

    matched++;

    bool detail = logged++ < logLimit;

    // a copy made by this hook (replicate) carries the index of its target
    std::string name = packet->getName();
    size_t mark = name.rfind("#copy");

    if (mark != std::string::npos)
    {
        size_t target = atoi(name.c_str() + mark + 5);

        if (target >= targetInterfaces.size())
            throw cRuntimeError("Copy %s for an unknown target", name.c_str());

        requestInterface(packet, targetInterfaces[target]);

        if (detail)
            note(std::string(point) + " copy back in the hook, sent to " + targetNames[target] + ": " + describe(packet));

        return ACCEPT;
    }

    if (detail)
        note(std::string(point) + " " + action + ": " + describe(packet));

    if (action == "observe")
        return ACCEPT;

    acted++;

    if (action == "redirect")
    {
        int before = requestedInterface(packet);

        requestInterface(packet, targetInterfaces[0]);

        if (detail)
            note("  interface request " + interfaceName(before) + " -> " + interfaceName(targetInterfaces[0]));

        return ACCEPT;
    }

    if (action == "hold")
    {
        auto *timer = new cMessage("reinject");
        held[timer] = packet;
        heldSince[timer] = simTime();
        scheduleAfter(holdTime, timer);

        return QUEUE;
    }

    if (action == "replicate")
    {
        replicate(packet);
        return ACCEPT;
    }

    if (action == "insertHeader" || action == "updateHeader" || action == "removeHeader")
    {
        modifyHeader(packet);

        if (detail)
            note("  after " + action + ": " + describe(packet));

        return ACCEPT;
    }

    throw cRuntimeError("Unknown action '%s'", action.c_str());
}

void ProbeHook::replicate(Packet *packet)
{
    const Protocol *protocol = family == "ipv4" ? &Protocol::ipv4 : &Protocol::ipv6;

    // the copies enter the node again through its link-layer dispatcher, as
    // if received on the same interface; this hook then sends each one to its
    // target (see handle())
    for (size_t k = 1; k < targetInterfaces.size(); k++)
    {
        Packet *copy = packet->dup();
        copy->setName((std::string(packet->getName()) + "#copy" + std::to_string(k)).c_str());
        copy->removeTagIfPresent<InterfaceReq>();
        copy->addTagIfAbsent<PacketProtocolTag>()->setProtocol(protocol);

        auto dispatch = copy->addTagIfAbsent<DispatchProtocolReq>();
        dispatch->setProtocol(protocol);
        dispatch->setServicePrimitive(SP_INDICATION);

        send(copy, "lowerOut");
        copiesSent++;
    }

    requestInterface(packet, targetInterfaces[0]);
}

void ProbeHook::modifyHeader(Packet *packet)
{
#ifdef INET_WITH_IPv6
    // INET 4.7: the routing header is a chunk of its own right after the base
    // header, which names it as its next header (protocolId); the base
    // header's payloadLength counts it (Ipv6 trims anything beyond
    // payloadLength at the destination as padding)
    auto header = packet->removeAtFront<Ipv6Header>();
    bool hasRouting = header->getProtocolId() == IP_PROT_IPv6EXT_ROUTING;

    auto adjustPayloadLength = [&](B delta) {
        if (header->getPayloadLength() > B(0))     // -1: not set, 0: jumbo payload
            header->setPayloadLength(header->getPayloadLength() + delta);
    };

    if (action == "insertHeader")
    {
        const B length = B(8 + 2 * 16);

        auto routing = makeShared<Ipv6RoutingHeader>();
        routing->setRoutingType(253);       // experimental (RFC 4727, see SourceRouting.ned)
        routing->setSegmentsLeft(0);        // Ipv6 ignores it at the destination
        routing->setAddressArraySize(2);
        routing->setAddress(0, header->getDestAddress());
        routing->setAddress(1, Ipv6Address::UNSPECIFIED_ADDRESS);
        routing->setChunkLength(length);
        routing->setNextHeaderProtocol(header->getProtocolId());

        header->setProtocolId(IP_PROT_IPv6EXT_ROUTING);
        adjustPayloadLength(length);

        packet->insertAtFront(routing);
    }
    else if (action == "updateHeader")
    {
        if (hasRouting)
        {
            auto routing = packet->removeAtFront<Ipv6RoutingHeader>();
            routing->setAddress(1, L3AddressResolver().addressOf(node, L3AddressResolver::ADDR_IPv6).toIpv6());
            packet->insertAtFront(routing);
        }
        else
            note("  updateHeader: no routing header after the base header");
    }
    else if (action == "removeHeader")
    {
        if (hasRouting)
        {
            auto routing = packet->removeAtFront<Ipv6RoutingHeader>();
            header->setProtocolId(routing->getNextHeaderProtocol());
            adjustPayloadLength(B(0) - B(routing->getChunkLength()));
        }
        else
            note("  removeHeader: no routing header after the base header");
    }

    packet->insertAtFront(header);
#endif
}

void ProbeHook::handleMessage(cMessage *msg)
{
    auto it = held.find(msg);

    if (it == held.end())
        throw cRuntimeError("Unexpected message %s", msg->getName());

    const Packet *packet = it->second;
    simtime_t since = heldSince[msg];

    held.erase(it);
    heldSince.erase(msg);
    delete msg;

    if (logged < logLimit)
        note("reinjecting " + std::string(packet->getName()) + " after " + (simTime() - since).str() + "s");

    netfilter->reinjectQueuedDatagram(packet);
}

void ProbeHook::finish()
{
    note("summary: matched=" + std::to_string(matched) + " acted=" + std::to_string(acted)
         + " copiesSent=" + std::to_string(copiesSent) + " stillHeld=" + std::to_string(held.size()));

    recordScalar("matched", matched);
    recordScalar("acted", acted);
    recordScalar("copiesSent", copiesSent);
}
