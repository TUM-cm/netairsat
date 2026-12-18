//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

//
// A policy of the ground-satellite link: given the satellites a ground station
// can see, which one to link to, and when to decide again. The modules that
// implement it also implement the C++ interface IGroundLinkPolicy
// (IGroundLinkPolicy.h), which the GroundLinkController calls.
//
moduleinterface IGroundLinkPolicy
{
    @display("i=block/cogwheel");
}
