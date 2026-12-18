//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Probes;

//
// A netfilter hook of the INET probes P8 and P9 (docs/design.md): tries
// out on one node what the forwarding framework
// needs from INET's Ipv4 / Ipv6. It acts on the packets for one destination
// node (matchDestination) at one hook point:
//
//   observe       logs the packet (length, header, interface request)
//   redirect      sends it to the first of the target neighbours by an
//                 interface request, whatever the routing table says
//   hold          queues it (QUEUE) and reinjects it after holdTime
//   replicate     sends a copy to every target neighbour: the original to the
//                 first, the copies are injected into the node's link-layer
//                 dispatcher as if received again, and sent on by this hook
//                 to the other targets
//   insertHeader  (IPv6) adds a routing extension header (routing type 253,
//                 experimental) with two addresses
//   updateHeader  (IPv6) writes this node's address into the header's second
//                 address
//   removeHeader  (IPv6) removes the first extension header
//
// The findings go to logFile (see ProbeLog.h), the counts are recorded as
// scalars. Lives in a ProbeRouter (probeHook[]).
//
simple ProbeHook
{
    parameters:
        string family = default("ipv4");            // "ipv4" or "ipv6"

        // the network protocol module implementing INetfilter; empty:
        // "^.ipv4.ip" (IPv4) or "^.ipv6.ipv6" (IPv6)
        string netfilterModule = default("");

        // prerouting, forward, postrouting, localin or localout
        string hookPoint = default("prerouting");
        int priority = default(0);

        string action = default("observe");

        // the destination node (relative to the network) whose packets are
        // acted on; the target neighbours (redirect, replicate)
        string matchDestination;
        string targets = default("");

        double holdTime @unit(s) = default(20ms);

        // packets logged one by one before only counting them
        int logLimit = default(20);

        string logFile = default("");

        @display("i=block/filter");

    gates:
        // to the node's link-layer dispatcher (replicate)
        output lowerOut @loose;
}
