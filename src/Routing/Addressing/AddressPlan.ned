//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Addressing;

//
// The addressing of the routing (docs/design.md, addressing), at
// initialization (INET's NETWORK_ADDRESS_ASSIGNMENT stage, with the
// configurator, before the applications resolve addresses):
//
//  - every terminal owns prefixes: its prefixes / prefixes6 parameters, or by
//    default a block of terminalPrefixBase (IPv4) / terminalPrefixBase6 (IPv6)
//    per terminal, in the order of terminalIndex;
//  - every satellite gets a router address: satellite i the (i+1)-th address
//    of satelliteAddressBase (IPv4) / satelliteAddressBase6 (IPv6);
//  - the GSL interfaces carry router addresses, as /32 (/128): a satellite's
//    its own, a terminal's the first address of its first prefix. A GSL
//    interface needs an IPv4 address: INET's Ipv4 delivers every packet that
//    arrives on an interface without one to the node itself (probe P2). The
//    same holds for every interface behind a gate vector of unnumberedGates
//    (by default the GSLs, gslg): links that are connected and disconnected
//    at runtime;
//  - every ISL gets a /30 of islAddressBase, assigned in one pass (the
//    network configurator's address assignment is switched off in the
//    shells); the IPv6 ISL interfaces keep their link-local addresses only.
//
// IPv6 addresses are only assigned on nodes with IPv6 (hasIpv6).
//
// With check, at the end of initialization it verifies every node: the GSL
// interfaces carry their router address, every connected ISL interface has
// an IPv4 address, no address is used by two nodes, and the terminals'
// prefixes overlap neither each other, nor the satellites' addresses, nor an
// ISL address. Problems are logged and counted (addressingProblems); with
// checkFatal they stop the simulation.
//
simple AddressPlan
{
    parameters:
        string terminalPrefixBase = default("100.64.0.0/10");
        int terminalPrefixLength = default(24);
        string terminalPrefixBase6 = default("fd00::/32");
        int terminalPrefixLength6 = default(48);

        string satelliteAddressBase = default("10.255.0.0/16");
        string satelliteAddressBase6 = default("fd00:ffff::/96");

        // the ISLs: link k (in the order of the satellites and their gates)
        // gets the k-th /30 of the base, its lower satellite the first
        // address, the other the second; empty: the ISLs are left to the
        // network configurator (whose search for free subnets grows much
        // faster than the number of links: hours for a 3,000-link shell)
        string islAddressBase = default("10.0.0.0/16");

        // the gate vectors whose interfaces carry the node's router address
        // (space-separated)
        string unnumberedGates = default("gslg");

        bool check = default(true);
        bool checkFatal = default(false);

        @display("i=block/table");
}
