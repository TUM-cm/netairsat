// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IDropReasonSource.h

#ifndef __NETAIRSAT_IDROPREASONSOURCE_H
#define __NETAIRSAT_IDROPREASONSOURCE_H

//
// A module emitting packetDropped with INET's generic reason
// (OTHER_PACKET_DROP) that can say more: the reason of the drop it is
// emitting now, for listeners such as the measurement. Implemented by
// ForwardingHook (a protocol's drop reasons).
//
class IDropReasonSource
{
  public:
    virtual ~IDropReasonSource() {}

    // valid during the packetDropped emission only
    virtual const char *getDropReason() const = 0;
};

#endif
