//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.LinkState;

//
// The neighbour view of a node with exact, instantaneous knowledge: taken
// from the LinkStateService at the time of the query (the node's links, the
// neighbours' positions from their mobility), and the node's own output
// queues. No messages are exchanged. A later implementation of the same
// interface learns the neighbours from beacons (stale by up to the beacon
// interval, at a cost in bandwidth), so the effect of realistic neighbour
// knowledge can be measured apart from the protocols.
//
simple OracleNeighbourView like INeighbourView
{
    parameters:
        // the network's LinkStateService (the view is a submodule of a node)
        string linkStateModule = default("^.^.linkState");

        @display("i=block/routing");
}
