//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.LinkState;

//
// What a node knows locally: its position, its neighbours, its own queues
// (docs/design.md, architecture). A submodule of the node
// (neighbourView); its modules also implement the C++ interface
// INeighbourView (INeighbourView.h).
//
moduleinterface INeighbourView
{
    @display("i=block/routing");
}
