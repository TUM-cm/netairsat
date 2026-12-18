//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Probes;

//
// Instrumentation of the INET probes (docs/design.md): runs a script
// of actions on the network at given times, and records what INET does in
// response. Everything it finds goes to logFile (see ProbeLog.h).
//
// The script: actions separated by ";" or new lines, each "<time> <action>
// <arguments>"; module paths are relative to the network, gates written as
// "<module>.<gate>[<index>]" (an inout gate: both directions):
//
//   connect <a.gate[i]> <b.gate[j]> <datarate> <delay>
//                           connects both directions at runtime, by a
//                           datarate channel each way (as the
//                           GroundLinkController does)
//   disconnect <a.gate[i]>  disconnects both directions
//   disable <a.gate[i]>     sets "disabled" on both channels of the link
//   enable <a.gate[i]>      clears it
//   route <node> <dest> <interface>
//                           adds IPv4 routes without a gateway over the
//                           interface; dest: "a.b.c.d/len", or a node (a /32
//                           for each of its addresses at that time)
//   route6 <node> <dest> <interface>
//                           the same for IPv6 (dest: "prefix/len", or a node:
//                           a /128 for each of its non-link-local addresses)
//   address <node> <interface> <a.b.c.d/len>
//                           sets the interface's IPv4 address and netmask
//                           (e.g. a borrowed router address on a GSL interface)
//   dump <node>...          interfaces (state, addresses), their queues (type,
//                           parameters, length) and the routing tables
//   state <node> <interface>
//                           one line: up, carrier, link, queue length
//   watch <node> <interface> <interval>
//                           "state" every interval until the end
//
// Recorded throughout the run:
//  - every packet drop (INET's packetDropped signal), with module and reason;
//  - every interface state change (INET's interfaceStateChanged signal);
//  - per link (channel) and packet name, the messages sent (OMNeT++'s
//    messageSent signal, see countSignals), at the end of the run;
//  - the flow between senderApp and receiverApp: sent, received, dropped with
//    a reason, and the rest (lost without a trace), at the end of the run.
//
simple ProbeMonitor
{
    parameters:
        string script = default("");

        // signals counted per sender, receiver and packet name; "messageSent"
        // is emitted by the channels, so the counts are per link
        string countSignals = default("messageSent");

        // packet names counted (after stripping sequence numbers, e.g.
        // "UdpBasicAppData-12" counts as "UdpBasicAppData"): exact names or
        // prefixes ending in "*", separated by spaces; "*": all
        string countPackets = default("*");

        // the flow whose losses are accounted (modules relative to the
        // network, e.g. "hostA.app[0]"), and the name of its packets
        string senderApp = default("");
        string receiverApp = default("");
        string flowPacket = default("UdpBasicAppData");

        // drops logged one by one before only counting them
        int logLimit = default(100);

        string logFile = default("");

        @display("i=block/cogwheel");
}
