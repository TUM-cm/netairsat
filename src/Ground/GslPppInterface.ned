//
// Copyright (C) 2005 OpenSim Ltd.
// Copyright (C) 2026 Technical University of Munich
// Modified for this project in 2026: GslPpp in place of Ppp (see below).
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.linklayer.contract.IPppInterface;
import inet.networklayer.common.NetworkInterface;
import inet.queueing.contract.IPacketQueue;
import inet.queueing.contract.ITrafficConditioner;

//
// The PPP interface of a ground-satellite link: INET's PppInterface (same
// structure, same defaults), with GslPpp in place of Ppp, which survives a
// disconnect in the middle of a transmission (see GslPpp.h). PppInterface
// fixes the type of its ppp submodule, hence a module of its own; INET itself
// is not changed.
//
module GslPppInterface extends NetworkInterface like IPppInterface
{
    parameters:
        string interfaceTableModule;
        *.interfaceTableModule = default(absPath(this.interfaceTableModule));

    gates:
        input upperLayerIn;
        output upperLayerOut;
        inout phys @labels(PppFrame);

    submodules:
        ingressTC: <default("OmittedTrafficConditioner")> like ITrafficConditioner {
            @display("p=500,100");
        }
        egressTC: <default("OmittedTrafficConditioner")> like ITrafficConditioner {
            @display("p=300,100");
        }
        queue: <default("DropTailQueue")> like IPacketQueue {
            packetCapacity = default(10000);
            @display("p=300,200;q=l2queue");
        }
        ppp: GslPpp {
            @display("p=500,300");
        }

    connections:
        upperLayerIn --> { @display("m=n"); } --> egressTC.in;
        egressTC.out --> queue.in;
        queue.out --> ppp.upperLayerIn;
        phys <--> { @display("m=s"); } <--> ppp.phys;
        ppp.upperLayerOut --> ingressTC.in;
        ingressTC.out --> { @display("m=n"); } --> upperLayerOut;
}
