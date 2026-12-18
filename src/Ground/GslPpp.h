// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// GslPpp.h

#ifndef __NETAIRSAT_GSLPPP_H
#define __NETAIRSAT_GSLPPP_H

#include "inet/linklayer/ppp/Ppp.h"

//
// INET's Ppp for the ground-satellite links, with one fix: when the link is
// disconnected in the middle of a transmission, Ppp cancels the transmission
// (endTransmissionEvent, curTxPacket) but keeps the frame itself
// (currentTxFrame of MacProtocolBase). After the next connect it then
// believes it is still transmitting and never sends again: the link stays up
// with a growing queue (INET 4.7, probe P2 in simulations/probes). Here the frame is
// released as well. The GSLs are disconnected and connected at runtime on
// every handover, so they need this; ISLs are disabled, not disconnected.
//
// The cut frame is not counted as a drop here: its truncated copy reaches the
// other end with a bit error and is dropped there (INCORRECTLY_RECEIVED).
//
class GslPpp : public inet::Ppp
{
  protected:
    virtual void refreshOutGateConnection(bool connected) override;
};

#endif
