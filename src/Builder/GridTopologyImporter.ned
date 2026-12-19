//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Builder;

//
// Wires the ISL topology of a generated constellation shell (code/make_shell.py,
// docs/design.md). The shell's satellites are the network's sat[]
// vector, flown by INET's SatelliteMobility from the shell's TLE file; the
// grid file gives every satellite's position in the shell's grid (orbit row,
// slot), as recovered by the irregular-constellations tool.
//
// The links:
//   "hexGrid":  the hexGrid topology of the All But Regular paper (3 ISLs
//               per satellite), exactly as the irregular-constellations tool
//               built it: its links are taken as data from the grid file,
//               with patchHoles plus the links of its patched variant. The
//               satellites' islTerminals do not apply (the
//               irregular-constellations tool's terminal budgets do).
//   "plusGrid": our plusGrid, based on the +Grid of Bhattacherjee and Singla
//               (CoNEXT '19), derived from the grid positions: every
//               satellite links to the satellite in the next slot of its
//               orbit and to the one in the same slot of the next orbit row
//               (4 ISLs), with no link across a hole (empty slot or missing
//               orbit) or beyond a satellite's islTerminals. No patched
//               variant.
//
// The links connect the satellites' PPP interfaces (pppg gates: 0/1 within
// the orbit, 2/3 to the next/previous orbit). They are created while the
// network is built (ConstellationNetwork calls wireIsls()), like NED
// connections, so PPP and the network configurator find them in place.
// The satellites' positions are only known at initialization: then the
// delays are set, links that cut through the atmosphere or are out of
// [minIslLength, maxIslLength] are disabled, and the lengths of the links
// shared with the hexGrid are compared at t = 0 with the lengths the
// irregular-constellations tool computed from the same element sets (INET's
// propagation must agree with it). During the run the delays
// follow the satellite positions and the links are re-checked every
// updateInterval.
//
simple GridTopologyImporter
{
    parameters:
        // false: the satellites fly without ISLs
        bool enabled = default(true);

        // the shell's grid, set by the generated shell.ini as
        // readJSON(absFilePath("grid.json"))
        object grid = default({});

        // "hexGrid" or "plusGrid"
        string gridPattern = default("hexGrid");

        bool addIntraOrbitLinks = default(true);
        bool addInterOrbitLinks = default(true);

        // hexGrid only: the patched variant of the irregular-constellations
        // tool (its links bridging runs of empty slots within an orbit, in
        // addition to the naive hexGrid)
        bool patchHoles = default(false);

        // datarate of the ISLs (the satellites' PPP interfaces take it over);
        // the default is an assumption, not a measured value
        double islDatarate @unit(bps) = default(10Gbps);

        // links whose chord passes below Earth radius + this altitude are not
        // realizable: disabled as long as that holds (the default: 100 km, as
        // in the irregular-constellations tool)
        double atmosphereAltitude @unit(m) = default(100km);

        // links outside this distance range are disabled during the run (the
        // irregular-constellations tool's topologies have no length limits,
        // hence the wide defaults)
        int minIslLength @unit(m) = default(0km);
        int maxIslLength @unit(m) = default(10000km);

        // link distance/delay re-check interval
        double updateInterval @unit(s) = default(10s);

        // largest relative deviation between an imported link's length at
        // t = 0 and the irregular-constellations tool's length before a
        // warning
        double referenceLengthTolerance = default(0.01);

        // label the satellites with their grid position (orbit, slot)
        bool showGridAssignment = default(false);

        // links whose path crosses the map's west edge are drawn across the
        // whole map: they get this faint style (a connection's "ls" tag:
        // color, width, style "solid", "dot" or "da"), so they don't obscure
        // the rest of the constellation; the edge is the map visualizer's
        // minLongitude
        string mapModule = default("^.map");
        string seamLinkColor = default("#c8c8c8");
        int seamLinkWidth = default(2);
        string seamLinkStyle = default("da");

        // the absolute UTC epoch the simulation runs at, only recorded in the
        // dump (filled by the **.epoch ini entry)
        string epoch = default("");

        // links enabled or disabled by a maintenance (the number of channels,
        // one per direction, that flipped); the routing's LinkStateService
        // rebuilds its view on it
        @signal[islStateChanged](type=long);

        // if not empty, the ISL graph is written here in NetworkX node-link
        // JSON format after the topology has been built and its links checked
        string topologyDumpFile = default("");

        @display("i=block/network2");
}
