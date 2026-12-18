// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "GslPpp.h"

Define_Module(GslPpp);

void GslPpp::refreshOutGateConnection(bool connected)
{
    inet::Ppp::refreshOutGateConnection(connected);

    // a transmission cut by the disconnect: Ppp has cancelled it, release the
    // frame it was sending so the next connect starts with the queue
    if (!connected && currentTxFrame != nullptr && !endTransmissionEvent->isScheduled())
        deleteCurrentTxFrame();
}
