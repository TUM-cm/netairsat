// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "AddressPlan.h"

#include <algorithm>
#include <cstring>
#include <set>

#include "inet/common/InitStages.h"
#include "inet/networklayer/common/L3AddressResolver.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/networklayer/contract/IInterfaceTable.h"
#include "inet/networklayer/ipv4/Ipv4InterfaceData.h"

#ifdef INET_WITH_IPv6
#include "inet/networklayer/ipv6/Ipv6InterfaceData.h"
#endif

Define_Module(AddressPlan);

using namespace inet;

// "a.b.c.d/len", normalized to the network address
static Ipv4Prefix parsePrefix(const std::string& text)
{
    size_t slash = text.find('/');

    if (slash == std::string::npos)
        throw cRuntimeError("Prefix '%s': expected '<a.b.c.d>/<length>'", text.c_str());

    Ipv4Prefix prefix;
    prefix.length = atoi(text.c_str() + slash + 1);

    if (prefix.length < 0 || prefix.length > 32)
        throw cRuntimeError("Prefix '%s': invalid length", text.c_str());

    prefix.address = Ipv4Address(text.substr(0, slash).c_str()).doAnd(Ipv4Address::makeNetmask(prefix.length));

    return prefix;
}

// "<ipv6>/len", normalized to the network address
static Ipv6Prefix parsePrefix6(const std::string& text)
{
    size_t slash = text.find('/');

    if (slash == std::string::npos)
        throw cRuntimeError("Prefix '%s': expected '<ipv6 address>/<length>'", text.c_str());

    Ipv6Prefix prefix;
    prefix.length = atoi(text.c_str() + slash + 1);

    if (prefix.length < 0 || prefix.length > 128)
        throw cRuntimeError("Prefix '%s': invalid length", text.c_str());

    prefix.address = Ipv6Address(text.substr(0, slash).c_str()).getPrefix(prefix.length);

    return prefix;
}

// base + k * 2^shift
static Ipv4Address offset(const Ipv4Address& base, uint64_t k, int shift)
{
    uint64_t value = (uint64_t)base.getInt() + (k << shift);

    if (value > 0xffffffffULL)
        throw cRuntimeError("Address %s + %llu * 2^%d is beyond the IPv4 address space",
                            base.str().c_str(), (unsigned long long)k, shift);

    return Ipv4Address((uint32_t)value);
}

// base + k * 2^shift, on the 128 bits of the address
static Ipv6Address offset6(const Ipv6Address& base, uint64_t k, int shift)
{
    uint32_t words[4];
    const uint32_t *baseWords = base.words();

    for (int i = 0; i < 4; i++)
        words[i] = baseWords[i];

    uint32_t add[4] = {0, 0, 0, 0};

    for (int bit = 0; bit < 64; bit++)
    {
        if (!((k >> bit) & 1))
            continue;

        int position = bit + shift;

        if (position >= 128)
            throw cRuntimeError("Address %s + %llu * 2^%d is beyond the IPv6 address space",
                                base.str().c_str(), (unsigned long long)k, shift);

        add[3 - position / 32] |= 1u << (position % 32);
    }

    uint64_t carry = 0;

    for (int i = 3; i >= 0; i--)
    {
        uint64_t sum = (uint64_t)words[i] + add[i] + carry;
        words[i] = (uint32_t)sum;
        carry = sum >> 32;
    }

    if (carry)
        throw cRuntimeError("Address %s + %llu * 2^%d is beyond the IPv6 address space",
                            base.str().c_str(), (unsigned long long)k, shift);

    return Ipv6Address(words[0], words[1], words[2], words[3]);
}

int AddressPlan::numInitStages() const
{
    return NUM_INIT_STAGES;
}

void AddressPlan::initialize(int stage)
{
    if (stage == INITSTAGE_LOCAL)
    {
        for (const auto& name : cStringTokenizer(par("unnumberedGates").stringValue()).asVector())
            unnumberedGates.insert(name);
    }
    // with the network configurator: the interfaces' protocol data exist
    // (NETWORK_CONFIGURATION), the applications resolve addresses later
    else if (stage == INITSTAGE_NETWORK_ADDRESS_ASSIGNMENT)
    {
        plan();
        assign();

        if (*par("islAddressBase").stringValue())
            assignIsls();
    }
    else if (stage == INITSTAGE_LAST && par("check").boolValue())
    {
        long problems = checkAddresses();

        recordScalar("addressingProblems", problems);

        if (problems > 0 && par("checkFatal").boolValue())
            throw cRuntimeError("Addressing check: %ld problems, the first: %s (all in the log)",
                                problems, firstProblem.c_str());
    }
}

void AddressPlan::handleMessage(cMessage *msg)
{
    throw cRuntimeError("AddressPlan receives no messages");
}

void AddressPlan::plan()
{
    cModule *network = getSimulation()->getSystemModule();

    satelliteBase = parsePrefix(par("satelliteAddressBase").stdstringValue());
    satelliteBase6 = parsePrefix6(par("satelliteAddressBase6").stdstringValue());

    // the satellites: sat[i] gets the (i+1)-th address of the base
    for (int i = 0; ; i++)
    {
        cModule *sat = network->getSubmodule("sat", i);

        if (!sat)
            break;

        if ((uint64_t)i + 2 >= (1ULL << (32 - satelliteBase.length)))
            throw cRuntimeError("satelliteAddressBase %s is too small for %d satellites",
                                satelliteBase.str().c_str(), i + 1);

        NodeAddresses node;
        node.module = sat;
        node.satellite = true;
        node.index = i;
        node.routerAddress = offset(satelliteBase.address, i + 1, 0);
        node.routerAddress6 = offset6(satelliteBase6.address, i + 1, 0);
        nodes.push_back(node);
    }

    // the terminals, in the order of terminalIndex
    std::vector<cModule *> terminals;

    for (cModule::SubmoduleIterator it(network); !it.end(); ++it)
        if ((*it)->hasPar("terminalIndex"))
            terminals.push_back(*it);

    std::sort(terminals.begin(), terminals.end(), [](cModule *x, cModule *y) {
        return x->par("terminalIndex").intValue() < y->par("terminalIndex").intValue();
    });

    Ipv4Prefix base = parsePrefix(par("terminalPrefixBase").stdstringValue());
    Ipv6Prefix base6 = parsePrefix6(par("terminalPrefixBase6").stdstringValue());
    int length = par("terminalPrefixLength").intValue();
    int length6 = par("terminalPrefixLength6").intValue();

    if (length < base.length || length > 32)
        throw cRuntimeError("terminalPrefixLength %d does not fit terminalPrefixBase %s", length, base.str().c_str());

    if (length6 < base6.length || length6 > 128)
        throw cRuntimeError("terminalPrefixLength6 %d does not fit terminalPrefixBase6 %s", length6, base6.str().c_str());

    for (cModule *terminal : terminals)
    {
        int t = (int)terminal->par("terminalIndex").intValue();

        NodeAddresses node;
        node.module = terminal;
        node.index = t;

        // IPv4: the terminal's prefixes parameter, or the t-th block of the base
        std::string configured = terminal->hasPar("prefixes") ? terminal->par("prefixes").stdstringValue() : "";

        if (!configured.empty())
        {
            for (const auto& token : cStringTokenizer(configured.c_str()).asVector())
                node.prefixes.push_back(parsePrefix(token));
        }
        else
        {
            if (length - base.length < 63 && (uint64_t)t >= (1ULL << (length - base.length)))
                throw cRuntimeError("terminalPrefixBase %s holds too few /%d prefixes for terminal %d",
                                    base.str().c_str(), length, t);

            Ipv4Prefix prefix;
            prefix.address = offset(base.address, t, 32 - length);
            prefix.length = length;
            node.prefixes.push_back(prefix);
        }

        // IPv6: the terminal's prefixes6 parameter, or the t-th block of the base
        std::string configured6 = terminal->hasPar("prefixes6") ? terminal->par("prefixes6").stdstringValue() : "";

        if (!configured6.empty())
        {
            for (const auto& token : cStringTokenizer(configured6.c_str()).asVector())
                node.prefixes6.push_back(parsePrefix6(token));
        }
        else
        {
            if (length6 - base6.length < 63 && (uint64_t)t >= (1ULL << (length6 - base6.length)))
                throw cRuntimeError("terminalPrefixBase6 %s holds too few /%d prefixes for terminal %d",
                                    base6.str().c_str(), length6, t);

            Ipv6Prefix prefix;
            prefix.address = offset6(base6.address, t, 128 - length6);
            prefix.length = length6;
            node.prefixes6.push_back(prefix);
        }

        if (node.prefixes.empty() || node.prefixes6.empty())
            throw cRuntimeError("%s has no prefixes", terminal->getFullPath().c_str());

        // the router address: the first address of the first prefix
        node.routerAddress = offset(node.prefixes[0].address, 1, 0);
        node.routerAddress6 = offset6(node.prefixes6[0].address, 1, 0);

        nodes.push_back(node);
    }

    for (size_t i = 0; i < nodes.size(); i++)
    {
        const NodeAddresses& node = nodes[i];
        nodeOf[node.module] = i;
        nodeByRouterAddress6[node.routerAddress6] = node.module;

        // overlapping prefixes are a problem of the check; the first keeps it
        for (const auto& prefix : node.prefixes)
        {
            terminalByPrefix.emplace(std::make_pair(prefix.length, prefix.address), node.module);
            prefixLengths.insert(prefix.length);
        }

        for (const auto& prefix : node.prefixes6)
        {
            terminalByPrefix6.emplace(std::make_pair(prefix.length, prefix.address), node.module);
            prefixLengths6.insert(prefix.length);
        }
    }

    EV_INFO << "Address plan: " << nodes.size() - terminals.size() << " satellites from "
            << satelliteBase.str() << ", " << terminals.size() << " terminals from " << base.str()
            << " (/" << length << " each) and " << base6.str() << " (/" << length6 << " each)" << endl;
}

std::vector<NetworkInterface *> AddressPlan::unnumberedInterfaces(cModule *node) const
{
    std::vector<NetworkInterface *> result;
    IInterfaceTable *interfaces = L3AddressResolver().findInterfaceTableOf(node);

    if (!interfaces)
        return result;

    for (int i = 0; i < interfaces->getNumInterfaces(); i++)
    {
        NetworkInterface *ie = interfaces->getInterface(i);
        int gateId = ie->getNodeOutputGateId();

        if (gateId >= 0 && unnumberedGates.count(node->gate(gateId)->getBaseName()))
            result.push_back(ie);
    }

    return result;
}

void AddressPlan::assign()
{
    long assigned = 0, assigned6 = 0;

    for (const auto& node : nodes)
    {
        for (NetworkInterface *ie : unnumberedInterfaces(node.module))
        {
            if (auto ipv4 = ie->findProtocolDataForUpdate<Ipv4InterfaceData>())
            {
                ipv4->setIPAddress(node.routerAddress);
                ipv4->setNetmask(Ipv4Address::makeNetmask(32));
                assigned++;
            }

#ifdef INET_WITH_IPv6
            if (auto ipv6 = ie->findProtocolDataForUpdate<Ipv6InterfaceData>())
            {
                // no duplicate address detection, no expiry (0: infinite)
                if (!ipv6->hasAddress(node.routerAddress6))
                    ipv6->assignAddress(node.routerAddress6, false, SIMTIME_ZERO, SIMTIME_ZERO);
                assigned6++;
            }
#endif
        }
    }

    EV_INFO << "Address plan: router addresses on " << assigned << " unnumbered (GSL) interfaces (IPv4), "
            << assigned6 << " (IPv6)" << endl;
}

void AddressPlan::assignIsls()
{
    Ipv4Prefix base = parsePrefix(par("islAddressBase").stdstringValue());
    uint64_t capacity = base.length >= 30 ? 1 : 1ULL << (30 - base.length);
    uint64_t k = 0;

    for (const auto& node : nodes)
    {
        if (!node.satellite)
            continue;

        IInterfaceTable *interfaces = L3AddressResolver().findInterfaceTableOf(node.module);

        if (!interfaces || !node.module->hasGate("pppg"))
            continue;

        for (int g = 0; g < node.module->gateSize("pppg"); g++)
        {
            cGate *out = node.module->gate("pppg$o", g);

            if (!out->isConnectedOutside())
                continue;

            // the peer: the satellite at the other end, and its gate there
            cGate *peerIn = out->getNextGate();
            cModule *peer = peerIn ? peerIn->getOwnerModule() : nullptr;
            const NodeAddresses *peerAddresses = peer ? find(peer) : nullptr;

            if (!peerAddresses || !peerAddresses->satellite)
                continue;

            // each ISL once, from its lower satellite
            if (peerAddresses->index < node.index)
                continue;

            if (k >= capacity)
                throw cRuntimeError("islAddressBase %s holds too few /30 subnets for the shell's ISLs",
                                    base.str().c_str());

            NetworkInterface *ie = interfaces->findInterfaceByNodeOutputGateId(out->getId());
            cGate *peerOut = peer->gate("pppg$o", peerIn->getIndex());
            NetworkInterface *peerIe = L3AddressResolver().interfaceTableOf(peer)->findInterfaceByNodeOutputGateId(peerOut->getId());

            if (!ie || !peerIe)
                throw cRuntimeError("No interface behind ISL gate %s or %s", out->getFullPath().c_str(),
                                    peerOut->getFullPath().c_str());

            Ipv4Address subnet = offset(base.address, k, 2);

            for (auto pair : {std::make_pair(ie, 1), std::make_pair(peerIe, 2)})
            {
                auto ipv4 = pair.first->findProtocolDataForUpdate<Ipv4InterfaceData>();

                if (!ipv4)
                    continue;

                ipv4->setIPAddress(offset(subnet, pair.second, 0));
                ipv4->setNetmask(Ipv4Address::makeNetmask(30));
            }

            k++;
        }
    }

    EV_INFO << "Address plan: " << k << " ISLs addressed from " << base.str() << " (/30 each)" << endl;
}

long AddressPlan::checkAddresses()
{
    long problems = 0;

    auto report = [&](const std::string& what) {
        if (problems < 20)
            EV_WARN << "Addressing check: " << what << endl;
        if (problems == 0)
            firstProblem = what;
        problems++;
    };

    std::map<uint32_t, const cModule *> owner;     // IPv4 address -> node
    std::vector<std::pair<Ipv4Address, const cModule *>> islAddresses;

    for (const auto& node : nodes)
    {
        IInterfaceTable *interfaces = L3AddressResolver().findInterfaceTableOf(node.module);

        if (!interfaces)
        {
            report(std::string(node.module->getFullName()) + ": no interface table");
            continue;
        }

        for (int i = 0; i < interfaces->getNumInterfaces(); i++)
        {
            NetworkInterface *ie = interfaces->getInterface(i);

            if (ie->isLoopback())
                continue;

            int gateId = ie->getNodeOutputGateId();
            cGate *gate = gateId >= 0 ? node.module->gate(gateId) : nullptr;
            bool gsl = gate && unnumberedGates.count(gate->getBaseName());
            bool isl = gate && !strcmp(gate->getBaseName(), "pppg");
            std::string name = std::string(node.module->getFullName()) + "." + ie->getInterfaceName();

            if (auto ipv4 = ie->findProtocolData<Ipv4InterfaceData>())
            {
                Ipv4Address address = ipv4->getIPAddress();

                if (gsl && address != node.routerAddress)
                    report(name + ": " + address.str() + ", expected the router address " + node.routerAddress.str());

                if (isl && gate->isConnectedOutside())
                {
                    if (address.isUnspecified())
                        report(name + ": a connected ISL interface without an IPv4 address");
                    else
                        islAddresses.push_back({address, node.module});
                }

                if (!address.isUnspecified())
                {
                    auto it = owner.find(address.getInt());

                    if (it != owner.end() && it->second != node.module)
                        report(name + ": " + address.str() + " is also used by " + it->second->getFullName());

                    owner[address.getInt()] = node.module;
                }
            }

#ifdef INET_WITH_IPv6
            if (auto ipv6 = ie->findProtocolData<Ipv6InterfaceData>())
                if (gsl && !ipv6->hasAddress(node.routerAddress6))
                    report(name + ": without its IPv6 router address " + node.routerAddress6.str());
#endif
        }
    }

    // the terminals' prefixes: disjoint from each other, from the satellites'
    // addresses and from the ISL addresses
    for (size_t i = 0; i < nodes.size(); i++)
    {
        const auto& a = nodes[i];

        for (const auto& p : a.prefixes)
        {
            if (p.overlaps(satelliteBase))
                report(std::string(a.module->getFullName()) + ": prefix " + p.str() + " overlaps the satellites' " + satelliteBase.str());

            for (const auto& isl : islAddresses)
                if (p.contains(isl.first))
                    report(std::string(a.module->getFullName()) + ": prefix " + p.str() + " contains the ISL address "
                           + isl.first.str() + " of " + isl.second->getFullName());

            for (size_t j = i + 1; j < nodes.size(); j++)
                for (const auto& q : nodes[j].prefixes)
                    if (p.overlaps(q))
                        report(std::string(a.module->getFullName()) + ": prefix " + p.str() + " overlaps "
                               + nodes[j].module->getFullName() + "'s " + q.str());
        }

        for (const auto& p : a.prefixes6)
        {
            if (p.overlaps(satelliteBase6))
                report(std::string(a.module->getFullName()) + ": prefix " + p.str() + " overlaps the satellites' " + satelliteBase6.str());

            for (size_t j = i + 1; j < nodes.size(); j++)
                for (const auto& q : nodes[j].prefixes6)
                    if (p.overlaps(q))
                        report(std::string(a.module->getFullName()) + ": prefix " + p.str() + " overlaps "
                               + nodes[j].module->getFullName() + "'s " + q.str());
        }
    }

    for (const auto& isl : islAddresses)
        if (satelliteBase.contains(isl.first))
            report(std::string("ISL address ") + isl.first.str() + " of " + isl.second->getFullName()
                   + " is in the satellites' " + satelliteBase.str());

    EV_INFO << "Addressing check: " << nodes.size() << " nodes, " << owner.size() << " IPv4 addresses, "
            << islAddresses.size() << " on connected ISL interfaces; " << problems << " problems" << endl;

    return problems;
}

const AddressPlan::NodeAddresses *AddressPlan::find(const cModule *node) const
{
    auto it = nodeOf.find(node);

    return it != nodeOf.end() ? &nodes[it->second] : nullptr;
}

const std::vector<Ipv4Prefix>& AddressPlan::getPrefixes(const cModule *node) const
{
    const NodeAddresses *addresses = find(node);

    return addresses ? addresses->prefixes : noPrefixes;
}

const std::vector<Ipv6Prefix>& AddressPlan::getPrefixes6(const cModule *node) const
{
    const NodeAddresses *addresses = find(node);

    return addresses ? addresses->prefixes6 : noPrefixes6;
}

Ipv4Address AddressPlan::getRouterAddress(const cModule *node) const
{
    const NodeAddresses *addresses = find(node);

    if (!addresses)
        throw cRuntimeError("%s is not in the address plan", node->getFullPath().c_str());

    return addresses->routerAddress;
}

Ipv6Address AddressPlan::getRouterAddress6(const cModule *node) const
{
    const NodeAddresses *addresses = find(node);

    if (!addresses)
        throw cRuntimeError("%s is not in the address plan", node->getFullPath().c_str());

    return addresses->routerAddress6;
}

const cModule *AddressPlan::findTerminal(const Ipv4Address& address) const
{
    for (int length : prefixLengths)
    {
        auto it = terminalByPrefix.find(std::make_pair(length, address.doAnd(Ipv4Address::makeNetmask(length))));

        if (it != terminalByPrefix.end())
            return it->second;
    }

    return nullptr;
}

const cModule *AddressPlan::findTerminal(const Ipv6Address& address) const
{
    for (int length : prefixLengths6)
    {
        auto it = terminalByPrefix6.find(std::make_pair(length, address.getPrefix(length)));

        if (it != terminalByPrefix6.end())
            return it->second;
    }

    return nullptr;
}

const cModule *AddressPlan::findNodeByRouterAddress6(const Ipv6Address& address) const
{
    auto it = nodeByRouterAddress6.find(address);

    return it != nodeByRouterAddress6.end() ? it->second : nullptr;
}
