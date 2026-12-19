// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "GridTopologyImporter.h"

#include <algorithm>
#include <cmath>

#include "inet/common/InitStages.h"

Define_Module(GridTopologyImporter);

// The ISLs are wired while the network is built (wireIsls(), called by
// ConstellationNetwork), like connections written in NED: PPP and the network
// configurator find them in place when they initialize. Everything that needs
// the satellites' positions (delays, the atmosphere check, the length check
// against the irregular-constellations tool) follows at initialization, in a
// stage after the mobility: INET orders its stages by their declared
// dependencies only, and none of its stages depends on SINGLE_MOBILITY, so
// the order has to be declared here.
// (defined in namespace inet like INET's own stages, whose macros it uses)
namespace inet {
Define_InitStage(ISL_STATE);
Define_InitStage_Dependency(ISL_STATE, SINGLE_MOBILITY);
}

// accessors for the grid file, which readJSON() turns into cValueMap /
// cValueArray trees; they fail with a message naming the missing field
namespace {

const cValue& field(const cValueMap *map, const char *key, const char *what)
{
    if (!map->containsKey(key))
        throw cRuntimeError("Grid file: %s has no '%s' field", what, key);
    return map->get(key);
}

long intField(const cValueMap *map, const char *key, const char *what)
{
    const cValue& value = field(map, key, what);
    if (value.getType() != cValue::INT)
        throw cRuntimeError("Grid file: '%s' of %s is not an integer", key, what);
    return value.intValue();
}

double numberField(const cValueMap *map, const char *key, const char *what)
{
    const cValue& value = field(map, key, what);
    if (value.getType() == cValue::INT)
        return value.intValue();
    if (value.getType() == cValue::DOUBLE)
        return value.doubleValue();
    throw cRuntimeError("Grid file: '%s' of %s is not a number", key, what);
}

std::string stringField(const cValueMap *map, const char *key, const char *what)
{
    const cValue& value = field(map, key, what);
    if (value.getType() != cValue::STRING)
        throw cRuntimeError("Grid file: '%s' of %s is not a string", key, what);
    return value.stdstringValue();
}

const cValueArray *arrayField(const cValueMap *map, const char *key, const char *what)
{
    auto array = dynamic_cast<const cValueArray *>(field(map, key, what).objectValue());
    if (!array)
        throw cRuntimeError("Grid file: '%s' of %s is not a list", key, what);
    return array;
}

const cValueMap *mapElement(const cValueArray *array, int k, const char *what)
{
    auto map = dynamic_cast<const cValueMap *>(array->get(k).objectValue());
    if (!map)
        throw cRuntimeError("Grid file: entry %d of %s is not an object", k, what);
    return map;
}

} // namespace

int GridTopologyImporter::numInitStages() const
{
    return inet::NUM_INIT_STAGES;
}

void GridTopologyImporter::wireIsls()
{
    if (!par("enabled").boolValue())
        return;

    readParameters();

    discoverSatellites();

    readGrid();

    topology.assign(satellites.size(), NeighborInfo());
    createdLinks.clear();
    patchLinks.clear();
    linkChannels.clear();

    if (plusGrid)
        wirePlusGrid();
    else
        wireHexGrid();

    wired = true;
}

void GridTopologyImporter::readParameters()
{
    islDatarate = par("islDatarate").doubleValue();

    std::string pattern = par("gridPattern").stdstringValue();

    if (pattern != "hexGrid" && pattern != "plusGrid")
        throw cRuntimeError(
            "Unknown gridPattern '%s' (expected \"hexGrid\" or \"plusGrid\")",
            pattern.c_str());

    plusGrid = pattern == "plusGrid";

    addIntraLinks = par("addIntraOrbitLinks");
    addInterLinks = par("addInterOrbitLinks");
    patchHoles = par("patchHoles");

    // the patched variant is the patched hexGrid of the
    // irregular-constellations tool
    if (patchHoles && plusGrid)
        throw cRuntimeError("patchHoles is only available with gridPattern = \"hexGrid\" "
                            "(the irregular-constellations tool's patched hexGrid)");

    minIslLength = par("minIslLength");
    maxIslLength = par("maxIslLength");
    atmosphereAltitude = par("atmosphereAltitude").doubleValue();

    showGridAssignment = par("showGridAssignment");

    seamStyle.color = par("seamLinkColor").stdstringValue();
    seamStyle.width = par("seamLinkWidth").intValue();
    seamStyle.style = par("seamLinkStyle").stdstringValue();
}

void GridTopologyImporter::initialize(int stage)
{
    TopologyBuilderBase::initialize(stage);

    // after the mobility has placed the satellites (see INITSTAGE_ISL_STATE above)
    if (stage == inet::INITSTAGE_ISL_STATE)
    {
        if (!par("enabled").boolValue())
        {
            EV_INFO << "Importer disabled, no ISLs" << endl;
            return;
        }

        if (!wired)
            throw cRuntimeError(
                "The ISLs were not wired while the network was built: the "
                "network must be a ConstellationNetwork, whose C++ class calls "
                "wireIsls()");

        readCurrentState();

        for (auto& sat : satellites)
            sat.altitude = (sat.position.length() - 6378137.0) / 1000.0;

        // the map's west edge, for the links drawn across the whole map
        mapWestEdge = mapseam::westEdge(getModuleByPath(par("mapModule").stringValue()));

        checkLengths();

        // the first maintenance (delays, disabling the links out of the
        // length range or through the atmosphere, styles) is an event at
        // t = 0, not part of initialization: INET's interfaces follow a
        // channel's "disabled" flag (their carrier) only through the model
        // change notifications, which do not reach them during
        // initialization; a link disabled here would keep the carrier of its
        // interfaces, and IPv4 would route into it
        updateTimer = new cMessage("topologyUpdate");
        scheduleAt(simTime(), updateTimer);
    }
}

void GridTopologyImporter::handleMessage(cMessage *msg)
{
    if (msg == updateTimer)
    {
        maintainTopology();

        // after the first maintenance: the state at t = 0, and the dump
        if (!maintained)
        {
            maintained = true;
            reportLinkState();
            dumpTopology(par("topologyDumpFile").stringValue());
        }

        scheduleAt(
            simTime() +
            par("updateInterval").doubleValue(),
            updateTimer);
    }
    else
    {
        delete msg;
    }
}

void GridTopologyImporter::finish()
{
    if (updateTimer)
        cancelAndDelete(updateTimer);

    updateTimer = nullptr;
}

void GridTopologyImporter::readGrid()
{
    auto grid = dynamic_cast<const cValueMap *>(par("grid").objectValue());

    if (!grid || !grid->containsKey("satellites"))
        throw cRuntimeError(
            "No grid: the grid parameter must be set to readJSON(...) of a "
            "grid.json written by code/make_shell.py (run one of the "
            "generated configs)");

    orbits = intField(grid, "orbits", "the grid");
    slots = intField(grid, "slots", "the grid");

    if (orbits < 1 || slots < 1)
        throw cRuntimeError("Grid file: invalid grid size %d x %d", orbits, slots);

    auto entries = arrayField(grid, "satellites", "the grid");

    int numEntries = (int)entries->size();

    if (numEntries != (int)satellites.size())
        throw cRuntimeError(
            "Grid file lists %d satellites, but the network has %d: the "
            "generated config sets numSatellites, is it the one in use?",
            numEntries, (int)satellites.size());

    cells.assign(orbits, std::vector<int>(slots, -1));

    for (int k = 0; k < numEntries; k++)
    {
        auto entry = mapElement(entries, k, "satellites");

        int index = intField(entry, "index", "a satellite");
        int orbit = intField(entry, "orbit", "a satellite");
        int slot = intField(entry, "slot", "a satellite");

        if (index < 0 || index >= (int)satellites.size())
            throw cRuntimeError("Grid file: satellite index %d out of range", index);

        if (orbit < 0 || orbit >= orbits || slot < 0 || slot >= slots)
            throw cRuntimeError(
                "Grid file: satellite %d at orbit %d slot %d is outside the %d x %d grid",
                index, orbit, slot, orbits, slots);

        if (cells[orbit][slot] >= 0)
            throw cRuntimeError(
                "Grid file: satellites %d and %d both at orbit %d slot %d",
                cells[orbit][slot], index, orbit, slot);

        if (satellites[index].slot >= 0)
            throw cRuntimeError("Grid file: satellite %d listed twice", index);

        cells[orbit][slot] = index;

        SatelliteData& sat = satellites[index];
        sat.plane = orbit;
        sat.slot = slot;
        sat.module->par("planeId").setIntValue(orbit);
        sat.module->par("slotId").setIntValue(slot);

        if (showGridAssignment)
        {
            std::string label = "O" + std::to_string(orbit) + " S" + std::to_string(slot);
            cDisplayString& ds = sat.module->getDisplayString();
            ds.setTagArg("t", 0, label.c_str());
            ds.setTagArg("t", 2, "l");
        }
    }

    // the irregular-constellations tool's hexGrid: its naive links, and the
    // links its patched variant adds
    if (!grid->containsKey("hexgrid_links") || !grid->containsKey("hexgrid_patch_links"))
        throw cRuntimeError(
            "Grid file without the irregular-constellations tool's hexGrid links (hexgrid_links, "
            "hexgrid_patch_links): regenerate it with code/make_shell.py");

    readArtifactLinks(grid, "hexgrid_links", hexGridLinks);
    readArtifactLinks(grid, "hexgrid_patch_links", hexGridPatches);

    EV_INFO << "Grid: " << orbits << " orbits x " << slots << " slots, "
            << satellites.size() << " satellites, "
            << orbits * slots - (int)satellites.size() << " holes; the hexGrid: "
            << hexGridLinks.size() << " links, " << hexGridPatches.size() << " patches" << endl;
}

void GridTopologyImporter::readArtifactLinks(
    const cValueMap *grid,
    const char *key,
    std::vector<ArtifactLink>& links)
{
    links.clear();

    auto entries = arrayField(grid, key, "the grid");

    for (int k = 0; k < (int)entries->size(); k++)
    {
        auto entry = mapElement(entries, k, key);

        ArtifactLink link;
        link.a = intField(entry, "a", "a hexGrid link");
        link.b = intField(entry, "b", "a hexGrid link");
        link.kind = stringField(entry, "kind", "a hexGrid link");
        link.lengthKm = numberField(entry, "length_km", "a hexGrid link");

        if (link.a < 0 || link.b < 0 || link.a >= (int)satellites.size() || link.b >= (int)satellites.size() || link.a == link.b)
            throw cRuntimeError("Grid file: link %d-%d of %s out of range", link.a, link.b, key);

        if (link.kind != "intra_orbit" && link.kind != "inter_orbit" && link.kind != "patch")
            throw cRuntimeError("Grid file: link %d-%d of %s has an unknown kind '%s'",
                                link.a, link.b, key, link.kind.c_str());

        links.push_back(link);
    }
}

bool GridTopologyImporter::onlyHolesBetween(int orbit, int from, int to) const
{
    if (from == to)
        return false;

    for (int slot = (from + 1) % slots; slot != to; slot = (slot + 1) % slots)
    {
        int satellite = cells[orbit][slot];

        if (satellite >= 0 && !(satellite < (int)passOver.size() && passOver[satellite]))
            return false;
    }

    return true;
}

void GridTopologyImporter::wire(int a, int b, bool interOrbit, bool patch)
{
    std::pair<int,int> key(std::min(a, b), std::max(a, b));

    if (createdLinks.count(key))
        throw cRuntimeError("Satellites %d and %d are linked twice", a, b);

    // orient the link: `from` gets the forward / next-orbit gate
    int from = a;
    int to = b;
    int fromGate;
    int toGate;

    if (interOrbit)
    {
        if ((satellites[from].plane + 1) % orbits != satellites[to].plane)
            std::swap(from, to);

        if ((satellites[from].plane + 1) % orbits != satellites[to].plane)
            throw cRuntimeError("Inter-orbit link %d <-> %d between orbit rows %d and %d, which are not neighbours",
                                a, b, satellites[a].plane, satellites[b].plane);

        fromGate = 2;
        toGate = 3;
    }
    else
    {
        int orbit = satellites[a].plane;

        if (satellites[b].plane != orbit)
            throw cRuntimeError("Intra-orbit link %d <-> %d between orbit rows %d and %d",
                                a, b, orbit, satellites[b].plane);

        // forward: from `from`, only holes up to `to` (none for neighbouring slots)
        if (!onlyHolesBetween(orbit, satellites[from].slot, satellites[to].slot))
            std::swap(from, to);

        if (!onlyHolesBetween(orbit, satellites[from].slot, satellites[to].slot))
            throw cRuntimeError("Link %d <-> %d in orbit row %d passes over other satellites", a, b, orbit);

        fromGate = 0;
        toGate = 1;
    }

    // with two orbit rows, or two satellites in an orbit, both orientations
    // are valid: take the one whose gates are free
    auto gateTaken = [](cModule *module, int gate) {
        return module->gate("pppg$o", gate)->isConnected();
    };

    if (gateTaken(satellites[from].module, fromGate) || gateTaken(satellites[to].module, toGate))
        std::swap(from, to);

    if (gateTaken(satellites[from].module, fromGate) || gateTaken(satellites[to].module, toGate))
        throw cRuntimeError("No free ISL gates for link %d <-> %d", a, b);

    if (interOrbit)
    {
        topology[from].right = to;
        topology[to].left = from;
    }
    else
    {
        topology[from].forward = to;
        topology[to].backward = from;
    }

    linkChannels[key] = connectSatellitePair(satellites[from].module, fromGate, satellites[to].module, toGate);
    createdLinks.insert(key);

    if (patch)
        patchLinks.insert(key);
}

void GridTopologyImporter::wireHexGrid()
{
    // the irregular-constellations tool built the hexGrid (its terminal
    // budgets and atmosphere check included); its links are wired as they
    // are. The satellites' islTerminals do not apply.
    //
    // Satellites without any link in its graph (no laser terminals
    // there) count as holes when its patches are oriented: a patch may pass
    // over them.
    passOver.assign(satellites.size(), true);

    for (const auto* links : {&hexGridLinks, &hexGridPatches})
        for (const auto& link : *links)
            passOver[link.a] = passOver[link.b] = false;

    int skipped = 0;

    for (const auto& link : hexGridLinks)
    {
        bool interOrbit = link.kind == "inter_orbit";

        if (interOrbit ? !addInterLinks : !addIntraLinks)
        {
            skipped++;
            continue;
        }

        wire(link.a, link.b, interOrbit, link.kind == "patch");
    }

    // the irregular-constellations tool's patched graph can hold a patch
    // between two satellites that are already linked (a parallel link, e.g. in the 471 km / 53° shell
    // of 2026-09-30); a pair of satellites gets one ISL here
    int parallel = 0;

    if (patchHoles)
    {
        for (const auto& link : hexGridPatches)
        {
            if (!addIntraLinks)
            {
                skipped++;
                continue;
            }

            if (createdLinks.count(std::make_pair(std::min(link.a, link.b), std::max(link.a, link.b))))
            {
                parallel++;
                continue;
            }

            wire(link.a, link.b, false, true);
        }
    }

    EV_INFO << "hexGrid" << (patchHoles ? " (patched)" : "") << ", the irregular-constellations tool's links: wired "
            << createdLinks.size() << " ISLs"
            << (patchHoles ? " (" + std::to_string(patchLinks.size()) + " patches)" : std::string())
            << (skipped ? ", " + std::to_string(skipped) + " left out (addIntraOrbitLinks / addInterOrbitLinks)" : std::string())
            << (parallel ? ", " + std::to_string(parallel) + " patches parallel to an existing link left out" : std::string())
            << endl;

    if (hexGridLinks.empty())
        EV_WARN << "The irregular-constellations tool's hexGrid has no links for this shell: its satellites "
                << "have no laser terminals there (it gives them only to Starlink buses); "
                << "use the plusGrid" << endl;
}

void GridTopologyImporter::wirePlusGrid()
{
    passOver.clear();

    // our plusGrid, based on the +Grid of Bhattacherjee and Singla: every
    // satellite links to the satellite in the next slot of its orbit and to
    // the satellite in the same slot of the next orbit row, if there is one
    // and both have a laser terminal left
    std::vector<int> terminals(satellites.size(), 0);

    for (size_t i = 0; i < satellites.size(); i++)
        terminals[i] = (int)satellites[i].module->par("islTerminals").intValue();

    int holes = 0;
    int noTerminal = 0;

    auto tryLink = [&](int a, int b, bool interOrbit) {
        if (b < 0)
        {
            holes++;
            return;
        }

        if (a == b || createdLinks.count(std::make_pair(std::min(a, b), std::max(a, b))))
            return;

        if (terminals[a] == 0 || terminals[b] == 0)
        {
            noTerminal++;
            return;
        }

        wire(a, b, interOrbit, false);
        terminals[a]--;
        terminals[b]--;
    };

    for (int orbit = 0; orbit < orbits; orbit++)
    {
        for (int slot = 0; slot < slots; slot++)
        {
            int satellite = cells[orbit][slot];

            if (satellite < 0)
                continue;

            if (addIntraLinks && slots > 1)
                tryLink(satellite, cells[orbit][(slot + 1) % slots], false);

            if (addInterLinks && orbits > 1)
                tryLink(satellite, cells[(orbit + 1) % orbits][slot], true);
        }
    }

    EV_INFO << "plusGrid: wired " << createdLinks.size() << " ISLs; not wired: "
            << holes << " hole, " << noTerminal << " no terminal" << endl;
}

bool GridTopologyImporter::linkEnabled(const std::pair<int,int>& key) const
{
    auto it = linkChannels.find(key);
    return it != linkChannels.end() && !it->second->par("disabled").boolValue();
}

void GridTopologyImporter::reportLinkState()
{
    int disabled = 0;
    int disabledPatches = 0;

    for (const auto& key : createdLinks)
    {
        if (linkEnabled(key))
            continue;

        disabled++;
        disabledPatches += patchLinks.count(key);
    }

    EV_INFO << "ISLs at t = 0: " << (int)createdLinks.size() - disabled << " enabled, "
            << disabled << " disabled (through the atmosphere or out of the length range"
            << (patchHoles ? ", " + std::to_string(disabledPatches) + " of them patches" : std::string())
            << ")" << endl;
}

void GridTopologyImporter::checkLengths()
{
    // the lengths of the links that are both in the irregular-constellations
    // tool's hexGrid and wired here (all of them with the hexGrid, the shared
    // ones with the plusGrid), at t = 0: INET's propagation of the same
    // element sets must agree with the irregular-constellations tool's
    double tolerance = par("referenceLengthTolerance").doubleValue();

    int lengthChecked = 0;
    int lengthMismatches = 0;
    double largestDeviation = 0.0;

    for (const auto* links : {&hexGridLinks, &hexGridPatches})
    for (const auto& link : *links)
    {
        std::pair<int,int> key(std::min(link.a, link.b), std::max(link.a, link.b));

        if (!createdLinks.count(key) || link.lengthKm <= 0.0)
            continue;

        // length from INET's positions vs. the irregular-constellations tool's
        double lengthKm = (satellites[link.a].position - satellites[link.b].position).length() / 1000.0;
        double deviation = std::fabs(lengthKm - link.lengthKm) / link.lengthKm;

        lengthChecked++;
        largestDeviation = std::max(largestDeviation, deviation);

        if (deviation > tolerance)
        {
            if (lengthMismatches < 10)
                EV_WARN << "Link " << link.a << " <-> " << link.b << " (" << link.kind
                        << ") is " << lengthKm << " km long, the irregular-constellations tool says "
                        << link.lengthKm << " km" << endl;
            lengthMismatches++;
        }
    }

    EV_INFO << "Length check at t = 0: " << lengthChecked
            << " links compared with the irregular-constellations tool's, largest deviation "
            << largestDeviation * 100.0 << "%" << endl;

    if (lengthMismatches > 0)
        EV_WARN << lengthMismatches << " links deviate more than " << tolerance * 100.0
                << "% from the irregular-constellations tool's length: do the simulation epoch and the "
                << "TLE file match the grid file?" << endl;
}
