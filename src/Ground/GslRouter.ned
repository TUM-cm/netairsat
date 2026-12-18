//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.linklayer.contract.IPppInterface;
import inet.node.inet.Router;
import netairsat.Routing.Forwarding.IForwarding;
import netairsat.Routing.LinkState.INeighbourView;

//
// A router with ground-satellite link (GSL) interfaces of its own, separate
// from the PPP interfaces of the router (the inter-satellite links): a gate
// vector gslg[] with one PPP interface gsl[i] behind each gate, connected to
// the network layer like INET's own PPP interfaces. The gates are connected
// at runtime, by the GroundLinkController of a ground station, to the matching
// gates of a satellite.
//
// Gate numbering: every satellite has one GSL gate per ground station, and
// the ground station with index g always uses gate g of the satellite it links
// to, so any number of stations can link to the same satellite at once.
//
// The GSL interfaces are GslPppInterfaces: INET's PppInterface with a fix for
// links disconnected in the middle of a transmission (see GslPpp.h), which
// happens on every handover under traffic.
//
// neighbourView: what the node knows of its neighbours, for the routing
// (docs/design.md, architecture); none by default, the satellites
// and terminals of a ConstellationNetwork get an OracleNeighbourView.
//
// forwarder: the per-packet forwarding framework (docs/design.md,
// per-packet routing), e.g. Forwarding with SourceRouting; none by default (the
// routing tables alone).
//
module GslRouter extends Router
{
    parameters:
        int numGroundLinks = default(0);

    gates:
        inout gslg[numGroundLinks] @labels(PppFrame-conn) @allowUnconnected;

    submodules:
        gsl[sizeof(gslg)]: <default("GslPppInterface")> like IPppInterface {
            @display("p=300,1050,row,150;q=txQueue");
        }
        neighbourView: <default("")> like INeighbourView if typename != "" {
            @display("p=100,1050");
        }
        // not "forwarding": INET's routers have a parameter of that name (IP
        // forwarding on), which exists(forwarding) would find instead
        forwarder: <default("")> like IForwarding if typename != "" {
            @display("p=100,1150");
        }

    connections:
        for i=0..sizeof(gslg)-1 {
            gslg[i] <--> { @display("m=s"); } <--> gsl[i].phys;
            gsl[i].upperLayerOut --> li.in++;
            gsl[i].upperLayerIn <-- li.out++;
        }
        // into the network-layer dispatcher, right below Ipv4 and Ipv6: from
        // the link-layer one (li) an IPv4 indication may go to the Ethernet
        // layer of a node with Ethernet interfaces (only PPP in probe P8g)
        forwarder.lowerOut --> nl.in++ if exists(forwarder);
}
