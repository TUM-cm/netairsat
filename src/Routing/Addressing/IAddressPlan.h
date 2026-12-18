// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// IAddressPlan.h

#ifndef __NETAIRSAT_IADDRESSPLAN_H
#define __NETAIRSAT_IADDRESSPLAN_H

#include <omnetpp.h>

#include <algorithm>
#include <string>
#include <vector>

#include "inet/networklayer/contract/ipv4/Ipv4Address.h"
#include "inet/networklayer/contract/ipv6/Ipv6Address.h"

using namespace omnetpp;

//
// The addresses of the routing (docs/design.md, addressing): the
// prefixes every terminal owns, and the router address of every satellite and
// terminal, which its GSL interfaces carry. Implemented by AddressPlan.
//

struct Ipv4Prefix
{
    inet::Ipv4Address address;
    int length = 0;

    std::string str() const { return address.str() + "/" + std::to_string(length); }

    bool contains(const inet::Ipv4Address& a) const { return length == 0 || a.prefixMatches(address, length); }

    bool overlaps(const Ipv4Prefix& other) const
    {
        int shorter = std::min(length, other.length);
        return shorter == 0 || address.prefixMatches(other.address, shorter);
    }
};

struct Ipv6Prefix
{
    inet::Ipv6Address address;
    int length = 0;

    std::string str() const { return address.str() + "/" + std::to_string(length); }

    bool contains(const inet::Ipv6Address& a) const { return a.matches(address, length); }

    bool overlaps(const Ipv6Prefix& other) const
    {
        int shorter = std::min(length, other.length);
        return address.matches(other.address, shorter);
    }
};

class IAddressPlan
{
  public:
    virtual ~IAddressPlan() {}

    // a terminal's prefixes (empty for a satellite)
    virtual const std::vector<Ipv4Prefix>& getPrefixes(const cModule *node) const = 0;
    virtual const std::vector<Ipv6Prefix>& getPrefixes6(const cModule *node) const = 0;

    // the address the node's GSL interfaces carry: a satellite's own router
    // address, a terminal's the first address of its first prefix
    virtual inet::Ipv4Address getRouterAddress(const cModule *node) const = 0;
    virtual inet::Ipv6Address getRouterAddress6(const cModule *node) const = 0;

    // the terminal owning an address by its prefixes (the longest match),
    // nullptr: none. One lookup for all nodes, instead of a list of every
    // terminal's prefixes on each (thousands of aircraft)
    virtual const cModule *findTerminal(const inet::Ipv4Address& address) const = 0;
    virtual const cModule *findTerminal(const inet::Ipv6Address& address) const = 0;

    // the node (satellite or terminal) whose IPv6 router address this is,
    // nullptr: none
    virtual const cModule *findNodeByRouterAddress6(const inet::Ipv6Address& address) const = 0;
};

#endif
