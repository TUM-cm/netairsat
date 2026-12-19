// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "TopologyBuilderBase.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>

#include "../Common/LineOfSight.h"

// the ISLs connect the satellites' PPP interfaces: INET's Router creates one
// PPP interface ppp[i] per pppg[i] gate
static const char *ISL_OUT = "pppg$o";
static const char *ISL_IN = "pppg$i";

// emitted by maintainTopology() when links are enabled or disabled
static simsignal_t islStateChangedSignal = cComponent::registerSignal("islStateChanged");

void TopologyBuilderBase::collectLinks(std::vector<ProvidedLink>& links) const
{
    for (const auto& sat : satellites)
    {
        for (const auto& entry : sat.channels)
        {
            int gate = entry.first;
            cDatarateChannel *channel = entry.second;

            if (!channel)
                continue;

            cGate *out = sat.module->gate(ISL_OUT, gate);
            cGate *remoteIn = out->getNextGate();

            if (!remoteIn)
                continue;

            cModule *remote = remoteIn->getOwnerModule();
            int remoteIndex = remote->getIndex();

            if (remoteIndex < 0 || remoteIndex >= (int)satellites.size() || satellites[remoteIndex].module != remote)
                continue;

            // each ISL once, from its lower satellite index
            if (remoteIndex < sat.index)
                continue;

            cGate *remoteOut = remote->gate(ISL_OUT, remoteIn->getIndex());
            cChannel *back = remoteOut->getChannel();

            ProvidedLink link;
            link.kind = patchLinks.count(std::make_pair(sat.index, remoteIndex)) ? LinkKind::ISL_PATCH
                        : gate < 2 ? LinkKind::ISL_INTRA : LinkKind::ISL_INTER;
            link.a = sat.module;
            link.aOut = out;
            link.b = remote;
            link.bOut = remoteOut;
            link.enabled = !channel->par("disabled").boolValue() && !(back && back->par("disabled").boolValue());

            links.push_back(link);
        }
    }
}

void TopologyBuilderBase::discoverSatellites()
{
    satellites.clear();

    cModule *network = getParentModule();

    int index = 0;

    while (true)
    {
        cModule *sat = network->getSubmodule("sat", index);

        if (!sat)
            break;

        SatelliteData data;

        data.index = index;
        data.module = sat;

        satellites.push_back(data);

        index++;
    }

    EV_INFO << "Discovered " << satellites.size() << " satellites" << endl;
}

void TopologyBuilderBase::readCurrentState()
{
    for (auto& sat : satellites)
    {
        auto *mob =
            dynamic_cast<inet::IMobility *>(
                sat.module->getSubmodule("mobility"));

        if (!mob)
        {
            throw cRuntimeError(
                "Satellite %s mobility does not implement IMobility",
                sat.module->getFullPath().c_str());
        }

        sat.position =
            mob->getCurrentPosition();

        sat.velocity =
            mob->getCurrentVelocity();
    }
}

void TopologyBuilderBase::setChannelStyle(
    cDatarateChannel *ch,
    int gate,
    bool enabled,
    bool crossesSeam)
{
    // drawn across the whole map: faint, whatever its state, so it doesn't
    // obscure the rest of the constellation
    if (crossesSeam)
        seamStyle.apply(ch->getDisplayString());
    else if (!enabled)
    {
        ch->getDisplayString().setTagArg("ls", 0, "red");
        ch->getDisplayString().setTagArg("ls", 1, "1");
        ch->getDisplayString().setTagArg("ls", 2, "da");
    }
    else
    {
        if (gate < 2)
        {
            ch->getDisplayString().setTagArg("ls", 0, "green");
            ch->getDisplayString().setTagArg("ls", 1, "3");
        }
        else
        {
            ch->getDisplayString().setTagArg("ls", 0, "blue");
            ch->getDisplayString().setTagArg("ls", 1, "3");
        }
        ch->getDisplayString().setTagArg("ls", 2, "solid");
    }
}

cDatarateChannel *TopologyBuilderBase::connectSatellitePair(
    cModule *a,
    int aGate,
    cModule *b,
    int bGate)
{
    cGate *aOut =
        a->gate(ISL_OUT, aGate);

    cGate *aIn =
        a->gate(ISL_IN, aGate);

    cGate *bOut =
        b->gate(ISL_OUT, bGate);

    cGate *bIn =
        b->gate(ISL_IN, bGate);

    // the satellites are the sat[] vector, so the module index is the index
    // into satellites
    SatelliteData *satA = findSatellite(a);
    SatelliteData *satB = findSatellite(b);

    if (!satA || !satB)
        throw cRuntimeError("Failed to locate satellite information");

    // every ISL gate carries at most one link; silently keeping an existing
    // one would leave a half-wired graph
    if (aOut->isConnected() || bOut->isConnected())
        throw cRuntimeError(
            "pppg[%d] of %s or pppg[%d] of %s is already connected "
            "(are both topology builders enabled?)",
            aGate, a->getFullPath().c_str(),
            bGate, b->getFullPath().c_str());

    double distance = (satA->position - satB->position).length();

    double delay = distance / C;

    // the links are created while the network is built, like NED
    // connections: the channel is installed by connectTo() and then its
    // parameters are finalized; it is initialized with the rest of the
    // network (the delay is set from the positions at initialization)
    auto *chAB = cDatarateChannel::create("isl");
    chAB->par("disabled").setBoolValue(false);
    chAB->setDatarate(islDatarate);
    chAB->setDelay(delay);
    aOut->connectTo(bIn, chAB);
    chAB->finalizeParameters();
    satA->channels[aGate] = chAB;
    setChannelStyle(chAB, aGate, true, false);

    auto *chBA = cDatarateChannel::create("isl");
    chBA->par("disabled").setBoolValue(false);
    chBA->setDatarate(islDatarate);
    chBA->setDelay(delay);
    bOut->connectTo(aIn, chBA);
    chBA->finalizeParameters();
    satB->channels[bGate] = chBA;
    setChannelStyle(chBA, bGate, true, false);

    return chAB;
}

TopologyBuilderBase::SatelliteData *
TopologyBuilderBase::findSatellite(cModule *module)
{
    int index = module->getIndex();

    if (index < 0 || index >= (int)satellites.size() ||
        satellites[index].module != module)
        return nullptr;

    return &satellites[index];
}

void TopologyBuilderBase::maintainTopology()
{
    EV_INFO << "==== Maintaining Topology ====\n";
    readCurrentState();

    // channels (one per direction) whose state changed
    long flips = 0;

    for (auto& sat : satellites) {
        EV_INFO << "Checking sat " << sat.index << endl;
        for (auto& entry : sat.channels) {
            int gate = entry.first;
            EV_INFO << "\tGate " << gate;

            cDatarateChannel *channel =
                entry.second;

            if (!channel)
                continue;

            EV_INFO << "; Channel exists";

            cGate *outGate =
                sat.module->gate(ISL_OUT, gate);

            if (!outGate) {
                EV_INFO << endl;
                continue;
            }

            EV_INFO << "; Channel's outGate exists";

            cGate *remoteGate =
                outGate->getNextGate();

            if (!remoteGate) {
                EV_INFO << endl;
                continue;
            }

            EV_INFO << "; Channel remote gate exists";

            cModule *remoteModule =
                remoteGate->getOwnerModule();

            SatelliteData *remoteSat = findSatellite(remoteModule);

            if (!remoteSat) {
                EV_INFO << endl;
                continue;
            }

            EV_INFO << "; Channel remote satellite exists";

            double distance =
                (sat.position -
                 remoteSat->position).length();

            EV_INFO << "; Link distance: " << distance / 1e3 << "km; Link latency: " << distance * 1e3 / C << "ms" << endl;

            channel->setDelay(distance / C);

            if (distance > maxIslLength)
                EV_WARN << "\tLink distance (" << distance / 1e3 << "km) greater than allowed max length (" << maxIslLength / 1e3 << "km), link will be disabled...\n";

            if (distance < minIslLength)
                EV_WARN << "\tLink distance (" << distance / 1e3 << "km) lower than allowed min length (" << minIslLength / 1e3 << "km), link will be disabled...\n";

            bool realizable = linkIsRealizable(sat, *remoteSat);

            if (!realizable)
                EV_WARN << "\tLink cuts through the atmosphere, link will be disabled...\n";

            bool enabled = distance >= minIslLength && distance <= maxIslLength && realizable;

            if (channel->par("disabled").boolValue() == enabled)
                flips++;

            channel->par("disabled").setBoolValue(!enabled);

            setChannelStyle(channel, gate, enabled,
                            mapseam::crossesSeam(sat.position, remoteSat->position, mapWestEdge));
        }
    }

    // the routing's link state layer rebuilds its view
    if (flips > 0)
        emit(islStateChangedSignal, flips);
}

bool TopologyBuilderBase::linkIsRealizable(
    const SatelliteData& a,
    const SatelliteData& b) const
{
    if (atmosphereAltitude < 0)
        return true;

    return lineofsight::clearsEarth(a.position, b.position, atmosphereAltitude);
}

void TopologyBuilderBase::createParentDirectory(const char *fileName)
{
    std::filesystem::path parent = std::filesystem::path(fileName).parent_path();

    if (parent.empty())
        return;

    std::error_code ignored;
    std::filesystem::create_directories(parent, ignored);
}

void TopologyBuilderBase::dumpTopology(const char *fileName)
{
    if (!fileName || !*fileName)
        return;

    readCurrentState();

    createParentDirectory(fileName);

    std::ofstream out(fileName);

    if (!out.is_open())
        throw cRuntimeError(
            "Cannot open topology dump file '%s' for writing", fileName);

    // collect the undirected edges from the channels that are actually
    // connected; each ISL is built from two cDatarateChannels (one per
    // direction) registered in both endpoints' channel maps, so edges are
    // deduplicated on the (min,max) satellite index pair
    std::map<std::pair<int,int>, std::pair<cDatarateChannel *, int>> edges;

    for (auto& sat : satellites) {
        for (auto& entry : sat.channels) {
            int gate = entry.first;
            cDatarateChannel *ch = entry.second;

            if (!ch)
                continue;

            cGate *outGate =
                sat.module->gate(ISL_OUT, gate);

            if (!outGate)
                continue;

            cGate *remoteGate =
                outGate->getNextGate();

            if (!remoteGate)
                continue;

            cModule *remoteModule =
                remoteGate->getOwnerModule();

            SatelliteData *remoteSat = findSatellite(remoteModule);

            if (!remoteSat)
                continue;

            std::pair<int,int> edge(
                std::min(sat.index, remoteSat->index),
                std::max(sat.index, remoteSat->index));

            if (edges.find(edge) == edges.end())
                edges[edge] = {ch, gate};
        }
    }

    // only satellites with a grid/plane position are part of the graph (the
    // rest is outside the shell or misaligned), as in the
    // irregular-constellations tool's graphs
    std::vector<int> degree(satellites.size(), 0);

    for (auto& entry : edges) {
        degree[entry.first.first]++;
        degree[entry.first.second]++;
    }

    auto terminalsOf = [](const SatelliteData& sat) {
        return sat.module->hasPar("islTerminals") ? (int)sat.module->par("islTerminals").intValue() : 0;
    };

    size_t numNodes = 0;
    int terminalsAvailable = 0;
    int terminalsInUse = 0;

    for (auto& sat : satellites) {
        if (sat.slot < 0)
            continue;

        numNodes++;
        terminalsAvailable += terminalsOf(sat);
        terminalsInUse += degree[sat.index];
    }

    out << std::setprecision(12);

    // node-link format of NetworkX with the keys and units of the
    // irregular-constellations tool's topologies
    // (vendor/irregular-constellations, Topology::serialize)
    out << "{\n";
    out << "  \"directed\": false,\n";
    out << "  \"multigraph\": false,\n";

    out << "  \"graph\": {\n";
    out << "    \"builder\": \"" << getFullPath() << "\",\n";
    out << "    \"network\": \"" << getParentModule()->getFullPath() << "\",\n";
    out << "    \"epoch\": \"" << (hasPar("epoch") ? std::string(par("epoch").stringValue()) : std::string()) << "\",\n";
    out << "    \"simTime_s\": " << simTime().dbl() << ",\n";
    if (hasPar("gridPattern"))
        out << "    \"pattern\": \"" << par("gridPattern").stringValue() << "\",\n";
    out << "    \"numNodes\": " << numNodes << ",\n";
    out << "    \"numEdges\": " << edges.size() << ",\n";
    out << "    \"terminals_available\": " << terminalsAvailable << ",\n";
    out << "    \"terminals_in_use\": " << terminalsInUse << "\n";
    out << "  },\n";

    out << "  \"nodes\": [\n";

    size_t emittedNodes = 0;

    for (const auto& sat : satellites) {
        if (sat.slot < 0)
            continue;

        out << "    {\"id\": " << sat.index
            << ", \"name\": \"" << sat.module->getFullPath() << "\""
            << ", \"orbit\": " << sat.plane
            << ", \"slot\": " << sat.slot;

        // orbital elements only where a builder derived them
        if (sat.raan >= 0)
            out << ", \"raan_deg\": " << sat.raan * 180.0 / M_PI
                << ", \"arg_lat_deg\": " << sat.phase * 180.0 / M_PI;

        out << ", \"altitude_km\": " << sat.altitude
            << ", \"isl_terminals\": " << terminalsOf(sat)
            << ", \"isl_terminals_in_use\": " << degree[sat.index]
            << ", \"x_km\": " << sat.position.x / 1000.0
            << ", \"y_km\": " << sat.position.y / 1000.0
            << ", \"z_km\": " << sat.position.z / 1000.0
            << "}"
            << (++emittedNodes < numNodes ? "," : "") << "\n";
    }

    out << "  ],\n";

    out << "  \"links\": [\n";

    size_t emitted = 0;

    for (auto& entry : edges) {
        const std::pair<int,int>& edge = entry.first;
        cDatarateChannel *ch = entry.second.first;
        int gate = entry.second.second;

        const char *type =
            (gate >= 4 || patchLinks.count(edge)) ? "patch" :
            (gate < 2 ? "intra_orbit" : "inter_orbit");

        double distance =
            (satellites[edge.first].position -
             satellites[edge.second].position).length();

        bool disabled = ch->par("disabled").boolValue();

        out << "    {\"source\": " << edge.first
            << ", \"target\": " << edge.second
            << ", \"kind\": \"" << type << "\""
            << ", \"length_km\": " << distance / 1000.0
            << ", \"delay_ms\": " << distance / C * 1000.0
            << ", \"datarate_bps\": " << ch->getDatarate()
            << ", \"disabled\": " << (disabled ? "true" : "false")
            << "}"
            << (++emitted < edges.size() ? "," : "") << "\n";
    }

    out << "  ]\n";
    out << "}\n";

    out.close();

    EV_INFO << "Topology dumped to " << fileName << " ("
            << satellites.size() << " nodes, "
            << edges.size() << " edges)\n";
}
