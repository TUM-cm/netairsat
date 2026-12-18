// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IForwardingProtocol.h

#ifndef __NETAIRSAT_IFORWARDINGPROTOCOL_H
#define __NETAIRSAT_IFORWARDINGPROTOCOL_H

#include "inet/common/packet/Packet.h"

#include "ForwardingTypes.h"

//
// The decisions of a per-packet forwarding protocol (docs/design.md,
// per-packet routing), one call per node and stage: at the ingress it attaches its
// routing header (through the context's carrier) and picks the first hop, in
// transit it reads (and may update) the header and picks the next one, at
// the egress it may look at the header, which the hook then removes. One
// module type implements all stages and runs on every node; the context's
// stage and role tell it which part applies. The packet is the IPv6 datagram,
// base header in front.
//
class IForwardingProtocol
{
  public:
    virtual ~IForwardingProtocol() {}

    virtual ForwardingDecision forward(inet::Packet *packet, const ForwardingContext& context) = 0;
};

#endif
