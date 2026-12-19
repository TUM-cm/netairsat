// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IHeaderCarrier.h

#ifndef __NETAIRSAT_IHEADERCARRIER_H
#define __NETAIRSAT_IHEADERCARRIER_H

#include "inet/common/packet/Packet.h"

#include "ForwardingTypes.h"

//
// Where a protocol's routing header travels (docs/design.md, per-packet routing): the protocol says what is in it (RoutingSegments), the carrier how it
// is encoded on the packet. The packet is an IPv6 datagram, base header in
// front, and stays consistent (next header chain, payload length) after
// every call.
//
class IHeaderCarrier
{
  public:
    virtual ~IHeaderCarrier() {}

    // whether the packet carries a header of this carrier
    virtual bool has(const inet::Packet *packet) const = 0;

    // the header's contents; false if there is none
    virtual bool peek(const inet::Packet *packet, RoutingSegments& segments) const = 0;

    // adds the header (the packet has none)
    virtual void attach(inet::Packet *packet, const RoutingSegments& segments) = 0;

    // replaces the header's contents (e.g. DraRouting's new target in transit)
    virtual void update(inet::Packet *packet, const RoutingSegments& segments) = 0;

    // takes the header off (no-op without one)
    virtual void remove(inet::Packet *packet) = 0;

    // the header's size on the wire for the given contents
    virtual inet::B getLength(const RoutingSegments& segments) const = 0;
};

#endif
