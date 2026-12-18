//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.LinkState;

//
// The link state layer of the routing (docs/design.md, link state):
// one module in the network that knows every node and every link, with one
// source of truth, the modules that create the links:
//  - it finds the providers at initialization (every module implementing
//    ILinkStateProvider: the topology builder for the ISLs, the terminals'
//    GroundLinkControllers for the GSLs);
//  - it listens to their change signals (islStateChanged, linkChanged) at the
//    network module, rebuilds its view on the next query, and emits
//    linkStateChanged once per simulation time with changes, for every
//    consumer (the routing);
//  - it offers the global view (IGlobalLinkView, C++) and backs the nodes'
//    neighbour views (OracleNeighbourView).
//
// Nodes: the satellites sat[], then the terminals (every network submodule
// with a terminalIndex parameter) in the order of their terminalIndex.
//
// With check, it verifies after every change that its view matches the
// network itself: every link's gates connected to each other, the channels'
// disabled flags and the interfaces' carrier matching the link's state, and
// for every node the neighbours over enabled links equal to those found by
// scanning the node's ISL and GSL gates directly. Mismatches are logged and
// counted (checkMismatches); with checkFatal they stop the simulation.
//
simple LinkStateService
{
    parameters:
        // the grid importer, for the shell's parameters (grid file)
        string gridModule = default("^.gridImporter");

        // the address plan (AddressPlan), for the terminals' prefixes; without
        // one, a terminal's prefixes parameter as it is
        string addressingModule = default("^.addressing");

        bool check = default(true);
        bool checkFatal = default(false);

        // the check after every change (it scans every node's gates: for a
        // large shell, false and a checkInterval instead)
        bool checkOnChange = default(true);

        // in addition to (or instead of) the checks after changes; 0: none
        double checkInterval @unit(s) = default(0s);

        @display("i=block/network2");

        @signal[linkStateChanged](type=long);    // the view's version
        @signal[enabledIsls](type=long);
        @signal[disabledIsls](type=long);
        @signal[activeGsls](type=long);
        @signal[checkMismatches](type=long);

        @statistic[enabledIsls](title="enabled ISLs"; source=enabledIsls; record=vector,timeavg,min,max; interpolationmode=sample-hold);
        @statistic[disabledIsls](title="disabled ISLs"; source=disabledIsls; record=vector,timeavg,max; interpolationmode=sample-hold);
        @statistic[activeGsls](title="active GSLs"; source=activeGsls; record=vector,timeavg,min,max; interpolationmode=sample-hold);
        @statistic[checkMismatches](title="link state mismatches"; source=checkMismatches; record=sum,max);
}
