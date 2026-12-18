// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include "inet/common/INETDefs.h"
#include "inet/common/packet/Packet.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6ExtensionHeaders_m.h"
#include "inet/networklayer/ipv6/Ipv6Header.h"
#endif

#include "IHeaderCarrier.h"

using namespace omnetpp;
using namespace inet;

//
// See Ipv6RoutingHeaderCarrier.ned.
//
class Ipv6RoutingHeaderCarrier : public cSimpleModule, public IHeaderCarrier
{
  public:
    virtual bool has(const Packet *packet) const override;
    virtual bool peek(const Packet *packet, RoutingSegments& segments) const override;
    virtual void attach(Packet *packet, const RoutingSegments& segments) override;
    virtual void update(Packet *packet, const RoutingSegments& segments) override;
    virtual void remove(Packet *packet) override;
    virtual B getLength(const RoutingSegments& segments) const override;

  protected:
    virtual void handleMessage(cMessage *msg) override { throw cRuntimeError("Ipv6RoutingHeaderCarrier receives no messages"); }
};

Define_Module(Ipv6RoutingHeaderCarrier);

B Ipv6RoutingHeaderCarrier::getLength(const RoutingSegments& segments) const
{
    return B(8 + 16 * (int)segments.segments.size());
}

#ifdef INET_WITH_IPv6

// the base header's payloadLength counts the extension headers (-1: not
// set, 0: jumbo payload)
static void adjustPayloadLength(const Ptr<Ipv6Header>& header, B delta)
{
    if (header->getPayloadLength() > B(0))
        header->setPayloadLength(header->getPayloadLength() + delta);
}

static void fill(const Ptr<Ipv6RoutingHeader>& routing, const RoutingSegments& segments, B length)
{
    routing->setRoutingType(segments.type);
    routing->setSegmentsLeft(segments.segmentsLeft);
    routing->setAddressArraySize(segments.segments.size());

    for (size_t i = 0; i < segments.segments.size(); i++)
        routing->setAddress(i, segments.segments[i]);

    routing->setChunkLength(length);
}

bool Ipv6RoutingHeaderCarrier::has(const Packet *packet) const
{
    // the carrier's header is always the first after the base header
    return packet->peekAtFront<Ipv6Header>()->getProtocolId() == IP_PROT_IPv6EXT_ROUTING;
}

bool Ipv6RoutingHeaderCarrier::peek(const Packet *packet, RoutingSegments& segments) const
{
    auto header = packet->peekAtFront<Ipv6Header>();

    if (header->getProtocolId() != IP_PROT_IPv6EXT_ROUTING)
        return false;

    auto routing = packet->peekDataAt<Ipv6RoutingHeader>(header->getChunkLength());

    segments.type = routing->getRoutingType();
    segments.segmentsLeft = routing->getSegmentsLeft();
    segments.segments.resize(routing->getAddressArraySize());

    for (size_t i = 0; i < segments.segments.size(); i++)
        segments.segments[i] = routing->getAddress(i);

    return true;
}

void Ipv6RoutingHeaderCarrier::attach(Packet *packet, const RoutingSegments& segments)
{
    if (has(packet))
        throw cRuntimeError("attach: %s already carries a routing header", packet->getName());

    auto header = packet->removeAtFront<Ipv6Header>();
    B length = getLength(segments);

    auto routing = makeShared<Ipv6RoutingHeader>();
    fill(routing, segments, length);
    routing->setNextHeaderProtocol(header->getProtocolId());

    header->setProtocolId(IP_PROT_IPv6EXT_ROUTING);
    adjustPayloadLength(header, length);

    packet->insertAtFront(routing);
    packet->insertAtFront(header);
}

void Ipv6RoutingHeaderCarrier::update(Packet *packet, const RoutingSegments& segments)
{
    if (!has(packet))
        throw cRuntimeError("update: %s carries no routing header", packet->getName());

    auto header = packet->removeAtFront<Ipv6Header>();
    auto old = packet->removeAtFront<Ipv6RoutingHeader>();
    B length = getLength(segments);

    auto routing = makeShared<Ipv6RoutingHeader>();
    fill(routing, segments, length);
    routing->setNextHeaderProtocol(old->getNextHeaderProtocol());

    adjustPayloadLength(header, length - B(old->getChunkLength()));

    packet->insertAtFront(routing);
    packet->insertAtFront(header);
}

void Ipv6RoutingHeaderCarrier::remove(Packet *packet)
{
    if (!has(packet))
        return;

    auto header = packet->removeAtFront<Ipv6Header>();
    auto routing = packet->removeAtFront<Ipv6RoutingHeader>();

    header->setProtocolId(routing->getNextHeaderProtocol());
    adjustPayloadLength(header, B(0) - B(routing->getChunkLength()));

    packet->insertAtFront(header);
}

#else

bool Ipv6RoutingHeaderCarrier::has(const Packet *) const { return false; }
bool Ipv6RoutingHeaderCarrier::peek(const Packet *, RoutingSegments&) const { return false; }
void Ipv6RoutingHeaderCarrier::attach(Packet *, const RoutingSegments&) { throw cRuntimeError("INET was built without IPv6"); }
void Ipv6RoutingHeaderCarrier::update(Packet *, const RoutingSegments&) { throw cRuntimeError("INET was built without IPv6"); }
void Ipv6RoutingHeaderCarrier::remove(Packet *) {}

#endif
