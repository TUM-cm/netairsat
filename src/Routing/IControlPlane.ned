//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing;

//
// A control plane of the routing (docs/design.md, architecture): the
// network's routing submodule, replaceable by its typename, e.g. the central
// one (netairsat.Routing.Central.CentralRouting), or none (typename = "")
// for runs with per-packet protocols only.
//
moduleinterface IControlPlane
{
    @display("i=block/network");
}
