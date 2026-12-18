// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "GroundLinkController.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "inet/common/InitStages.h"

#include "../Common/LineOfSight.h"

Define_Module(GroundLinkController);

// SPEED_OF_LIGHT is INET's macro (INETDefs.h, included via IMobility.h)

static double dot(const inet::Coord& a, const inet::Coord& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

GroundLinkController::~GroundLinkController()
{
    cancelAndDelete(startTimer);
    cancelAndDelete(updateTimer);

    for (auto& link : links)
        cancelAndDelete(link.timer);
}

int GroundLinkController::numInitStages() const
{
    return inet::NUM_INIT_STAGES;
}

void GroundLinkController::initialize(int stage)
{
    // after the whole network is initialized: the satellites have their
    // positions and the ISLs are in place. The links themselves are only
    // made at runtime (the first decision is an event at t = 0): at runtime
    // OMNeT++ sets a new channel up inside connectTo(), during initialization
    // it does not, and PPP reads the channel as soon as it is connected.
    if (stage != inet::INITSTAGE_LAST)
        return;

    minElevationDeg = par("minElevation").doubleValue();
    maxRangeM = par("maxRange").doubleValue();
    atmosphereAltitudeM = par("atmosphereAltitude").doubleValue();
    gslDatarate = par("gslDatarate").doubleValue();
    updateInterval = par("updateInterval").doubleValue();

    if (updateInterval <= 0)
        throw cRuntimeError("updateInterval must be positive");

    gateName = par("gateName").stdstringValue();
    freeFarGate = !strcmp(par("farGate").stringValue(), "free");
    linkColor = par("linkColor").stdstringValue();

    mapWestEdge = mapseam::westEdge(getModuleByPath(par("mapModule").stringValue()));
    seamStyle.color = par("seamLinkColor").stdstringValue();
    seamStyle.width = par("seamLinkWidth").intValue();
    seamStyle.style = par("seamLinkStyle").stdstringValue();

    station = getModuleByPath(par("stationModule").stringValue());

    if (!station)
        throw cRuntimeError("Terminal module '%s' not found", par("stationModule").stringValue());

    // the terminal's gate number on every satellite, unique across all kinds
    // of terminals (ground stations first, then aircraft, then user
    // satellites), set by the network
    if (!station->hasPar("terminalIndex"))
        throw cRuntimeError("%s has no terminalIndex parameter, is it a SatelliteTerminal?",
                            station->getFullPath().c_str());

    terminalIndex = station->par("terminalIndex").intValue();

    stationMobility = dynamic_cast<inet::IMobility *>(station->getSubmodule("mobility"));

    if (!stationMobility)
        throw cRuntimeError("%s has no mobility submodule", station->getFullPath().c_str());

    cModule *policyModule = getModuleByPath(par("policyModule").stringValue());

    policy = dynamic_cast<IGroundLinkPolicy *>(policyModule);

    if (!policy)
        throw cRuntimeError("Policy module '%s' not found or not an IGroundLinkPolicy", par("policyModule").stringValue());

    // the far ends: the targets vector (sat[]) of the network the terminal
    // is in
    cModule *network = station->getParentModule();
    const char *targets = par("targets").stringValue();

    for (int i = 0; ; i++)
    {
        cModule *sat = network->getSubmodule(targets, i);

        if (!sat)
            break;

        auto *mobility = dynamic_cast<inet::IMobility *>(sat->getSubmodule("mobility"));

        if (!mobility)
            throw cRuntimeError("%s has no mobility submodule", sat->getFullPath().c_str());

        if (!sat->hasGate(gateName.c_str()))
            throw cRuntimeError("%s has no %s gates", sat->getFullPath().c_str(), gateName.c_str());

        satellites.push_back(sat);
        satelliteMobilities.push_back(mobility);
    }

    if (satellites.empty())
        throw cRuntimeError("The network has no %s[] to link to", targets);

    // every satellite has a GSL gate for every terminal
    if (!freeFarGate && satellites[0]->gateSize(gateName.c_str()) <= terminalIndex)
        throw cRuntimeError(
            "%s has %d %s gates, but %s needs gate %d: the satellites' "
            "numGroundLinks must equal the number of terminals (ground stations, aircraft and user satellites)",
            satellites[0]->getFullPath().c_str(), satellites[0]->gateSize(gateName.c_str()), gateName.c_str(),
            station->getFullPath().c_str(), terminalIndex);

    // without gates on the far ends no link could ever be made
    if (freeFarGate && satellites[0]->gateSize(gateName.c_str()) == 0)
        throw cRuntimeError("%s has no %s gates to link to",
                            satellites[0]->getFullPath().c_str(), gateName.c_str());

    // one link per interface of the terminal behind its gateName gates
    int numLinks = station->gateSize(gateName.c_str());

    if (numLinks < 1)
        throw cRuntimeError("%s has no %s interface", station->getFullPath().c_str(), gateName.c_str());

    links.resize(numLinks);

    for (int i = 0; i < numLinks; i++)
        links[i].timer = new cMessage("linkDecision", i);   // kind: the link

    linkChangedSignal = registerSignal("linkChanged");
    linkDurationSignal = registerSignal("linkDuration");
    linkElevationSignal = registerSignal("linkElevation");
    linkRangeSignal = registerSignal("linkRange");
    activeLinksSignal = registerSignal("activeLinks");
    gslDelaySignal = registerSignal("gslDelay");

    startTimer = new cMessage("start");
    updateTimer = new cMessage("update");

    unlinkedSince = simTime();

    emit(activeLinksSignal, 0L);

    scheduleAt(simTime(), startTimer);
    scheduleAt(simTime() + updateInterval, updateTimer);
}

void GroundLinkController::handleMessage(cMessage *msg)
{
    if (msg == startTimer)
        decide(GroundLinkReason::START, -1);
    else if (msg == updateTimer)
    {
        update();
        scheduleAt(simTime() + updateInterval, updateTimer);
    }
    else if (msg->getKind() >= 0 && msg->getKind() < (int)links.size() && msg == links[msg->getKind()].timer)
        decide(GroundLinkReason::SCHEDULED, msg->getKind());
    else
        throw cRuntimeError("Unexpected message %s", msg->getName());
}

void GroundLinkController::finish()
{
    if (numActiveLinks() == 0)
        timeWithoutLink += simTime() - unlinkedSince;

    recordScalar("timeWithoutLink", timeWithoutLink);
    recordScalar("activeLinksAtEnd", numActiveLinks());
}

void GroundLinkController::updateStationFrame()
{
    origin = stationMobility->getCurrentPosition();

    double r = origin.length();
    double h = std::sqrt(origin.x * origin.x + origin.y * origin.y);

    // the geocentric vertical; east along the parallel (any direction at a pole)
    up = inet::Coord(origin.x / r, origin.y / r, origin.z / r);
    east = h > 1e-6 ? inet::Coord(-origin.y / h, origin.x / h, 0.0) : inet::Coord(0.0, 1.0, 0.0);

    // north = up x east
    north = inet::Coord(
        up.y * east.z - up.z * east.y,
        up.z * east.x - up.x * east.z,
        up.x * east.y - up.y * east.x);
}

void GroundLinkController::lookAngles(
    const inet::Coord& satellite,
    double& elevationDeg,
    double& azimuthDeg,
    double& rangeM) const
{
    inet::Coord d(satellite.x - origin.x, satellite.y - origin.y, satellite.z - origin.z);

    rangeM = d.length();

    double sinElevation = dot(d, up) / rangeM;

    elevationDeg = std::asin(std::max(-1.0, std::min(1.0, sinElevation))) * 180.0 / M_PI;

    azimuthDeg = std::atan2(dot(d, east), dot(d, north)) * 180.0 / M_PI;

    if (azimuthDeg < 0)
        azimuthDeg += 360.0;
}

const char *GroundLinkController::whyNotVisible(
    int satellite,
    double& elevationDeg,
    double& azimuthDeg,
    double& rangeM) const
{
    inet::Coord position = satelliteMobilities[satellite]->getCurrentPosition();

    lookAngles(position, elevationDeg, azimuthDeg, rangeM);

    if (elevationDeg < minElevationDeg)
        return "below the elevation mask";

    if (maxRangeM >= 0 && rangeM > maxRangeM)
        return "out of range";

    if (atmosphereAltitudeM >= 0 && !lineofsight::clearsEarth(origin, position, atmosphereAltitudeM))
        return "behind the Earth";

    return nullptr;
}

int GroundLinkController::farGateFor(int satellite) const
{
    if (!freeFarGate)
        return terminalIndex;

    // the gates are shared with the other terminals' controllers: free is
    // what is not connected now
    cModule *sat = satellites[satellite];
    std::string half = gateName + "$o";
    int size = sat->gateSize(gateName.c_str());

    for (int i = 0; i < size; i++)
        if (!sat->gate(half.c_str(), i)->isConnectedOutside())
            return i;

    return -1;
}

std::vector<GroundLinkCandidate> GroundLinkController::visibleSatellites()
{
    std::vector<GroundLinkCandidate> candidates;

    // the link each satellite is on
    std::map<int, int> linkOf;

    for (int i = 0; i < (int)links.size(); i++)
        if (links[i].satellite >= 0)
            linkOf[links[i].satellite] = i;

    updateStationFrame();

    for (size_t i = 0; i < satellites.size(); i++)
    {
        double elevation, azimuth, range;

        if (whyNotVisible((int)i, elevation, azimuth, range))
            continue;

        auto it = linkOf.find((int)i);
        int link = it != linkOf.end() ? it->second : -1;

        // with farGate "free", a far end whose gates other terminals hold
        // all is no candidate (a linked one holds one of them for this
        // terminal)
        if (link < 0 && farGateFor((int)i) < 0)
            continue;

        GroundLinkCandidate candidate;
        candidate.satellite = (int)i;
        candidate.elevationDeg = elevation;
        candidate.azimuthDeg = azimuth;
        candidate.rangeKm = range / 1000.0;
        candidate.link = link;

        candidates.push_back(candidate);
    }

    return candidates;
}

void GroundLinkController::validate(
    const GroundLinkDecision& decision,
    int link,
    const std::vector<GroundLinkCandidate>& candidates) const
{
    if (decision.links.size() != links.size())
        throw cRuntimeError("The policy returned %d link assignments for %d links",
                            (int)decision.links.size(), (int)links.size());

    std::set<int> visible;

    for (const auto& candidate : candidates)
        visible.insert(candidate.satellite);

    // the satellites of the kept links first, so an assignment of the same
    // satellite to another link is caught whatever the order of the links
    std::set<int> taken;

    for (int i = 0; i < (int)links.size(); i++)
    {
        bool due = link < 0 || i == link;

        if (decision.links[i].satellite != GROUND_LINK_KEEP)
            continue;

        if (due)
            throw cRuntimeError("The policy kept link %d, which it was asked to decide", i);

        if (links[i].satellite >= 0)
            taken.insert(links[i].satellite);
    }

    for (int i = 0; i < (int)links.size(); i++)
    {
        const GroundLinkAssignment& assignment = decision.links[i];

        if (assignment.satellite == GROUND_LINK_KEEP)
            continue;

        if (assignment.satellite < -1)
            throw cRuntimeError("The policy assigned an invalid satellite %d to link %d", assignment.satellite, i);

        if (assignment.nextDecision <= simTime())
            throw cRuntimeError(
                "The policy asked to decide link %d again at %s, which is not in the future",
                i, assignment.nextDecision.str().c_str());

        if (assignment.satellite >= 0)
        {
            if (!visible.count(assignment.satellite))
                throw cRuntimeError(
                    "The policy chose satellite %d for link %d, which is not visible (not a candidate)",
                    assignment.satellite, i);

            if (!taken.insert(assignment.satellite).second)
                throw cRuntimeError("The policy put satellite %d on more than one link", assignment.satellite);
        }
    }
}

void GroundLinkController::decide(GroundLinkReason reason, int link)
{
    std::vector<GroundLinkCandidate> candidates = visibleSatellites();

    GroundLinkContext context;
    context.now = simTime();
    context.reason = reason;
    context.link = link;

    for (const auto& l : links)
    {
        GroundLinkState state;
        state.satellite = l.satellite;
        state.since = l.since;
        state.nextDecision = l.nextDecision;
        context.links.push_back(state);
    }

    GroundLinkDecision decision = policy->decide(context, candidates);

    validate(decision, link, candidates);

    std::map<int, const GroundLinkCandidate *> candidateOf;

    for (const auto& candidate : candidates)
        candidateOf[candidate.satellite] = &candidate;

    int before = numActiveLinks();

    // the satellite of every link before the decision
    std::vector<int> previous;

    for (const auto& l : links)
        previous.push_back(l.satellite);

    // first take down the links that change satellite, so a satellite moving
    // from one link to another is free again on its side
    for (int i = 0; i < (int)links.size(); i++)
    {
        int satellite = decision.links[i].satellite;

        if (satellite != GROUND_LINK_KEEP && satellite != links[i].satellite)
            disconnectLink(i);
    }

    // then make the new links and reschedule the decided ones
    for (int i = 0; i < (int)links.size(); i++)
    {
        const GroundLinkAssignment& assignment = decision.links[i];

        if (assignment.satellite == GROUND_LINK_KEEP)
            continue;

        if (assignment.satellite >= 0 && assignment.satellite != links[i].satellite)
        {
            const GroundLinkCandidate *chosen = candidateOf[assignment.satellite];

            connectLink(i, assignment.satellite, chosen->rangeKm * 1000.0);

            emit(linkElevationSignal, chosen->elevationDeg);
            emit(linkRangeSignal, chosen->rangeKm);
            emit(linkChangedSignal, (long)assignment.satellite);

            EV_INFO << station->getFullName() << " link " << i << ": linked to " << satellites[assignment.satellite]->getFullName()
                    << " (elevation " << chosen->elevationDeg << " deg, range " << chosen->rangeKm
                    << " km), next decision at " << assignment.nextDecision << endl;
        }
        else if (assignment.satellite >= 0)
            EV_INFO << station->getFullName() << " link " << i << ": keeps " << satellites[assignment.satellite]->getFullName()
                    << ", next decision at " << assignment.nextDecision << endl;
        else
        {
            // a link that had a satellite and has none now
            if (previous[i] >= 0)
                emit(linkChangedSignal, -1L);

            EV_INFO << station->getFullName() << " link " << i << ": no satellite, next decision at "
                    << assignment.nextDecision << endl;
        }

        links[i].nextDecision = assignment.nextDecision;

        cancelEvent(links[i].timer);
        scheduleAt(assignment.nextDecision, links[i].timer);
    }

    linkCountChanged(before);
}

void GroundLinkController::update()
{
    updateStationFrame();

    std::vector<int> lost;
    double shortestDelay = -1;

    for (int i = 0; i < (int)links.size(); i++)
    {
        if (links[i].satellite < 0)
            continue;

        double elevation, azimuth, range;

        const char *reason = whyNotVisible(links[i].satellite, elevation, azimuth, range);

        if (reason)
        {
            EV_INFO << satellites[links[i].satellite]->getFullName() << " of " << station->getFullName() << " link " << i
                    << " is no longer visible: " << reason << " (elevation " << elevation << " deg, range "
                    << range / 1000.0 << " km)" << endl;
            lost.push_back(i);
            continue;
        }

        setDelays(i, range);
        styleLink(i);

        double delay = range / SPEED_OF_LIGHT;

        if (shortestDelay < 0 || delay < shortestDelay)
            shortestDelay = delay;
    }

    // the delay of the shortest active link
    if (shortestDelay >= 0)
        emit(gslDelaySignal, SimTime(shortestDelay));

    // the links whose satellite set are decided early, one by one
    for (int i : lost)
        if (links[i].satellite >= 0)
            decide(GroundLinkReason::LOST_VISIBILITY, i);
}

int GroundLinkController::numActiveLinks() const
{
    int active = 0;

    for (const auto& link : links)
        if (link.satellite >= 0)
            active++;

    return active;
}

void GroundLinkController::linkCountChanged(int before)
{
    int after = numActiveLinks();

    if (after == before)
        return;

    if (before == 0)
        timeWithoutLink += simTime() - unlinkedSince;
    else if (after == 0)
        unlinkedSince = simTime();

    emit(activeLinksSignal, (long)after);
}

void GroundLinkController::connectLink(int link, int satellite, double rangeM)
{
    cModule *sat = satellites[satellite];
    int farGate = farGateFor(satellite);

    if (farGate < 0)
        throw cRuntimeError("%s has no free %s gate", sat->getFullPath().c_str(), gateName.c_str());

    // the terminal's gate of this link, and the satellite's gate for this
    // terminal (or the free one)
    std::string out = gateName + "$o";
    std::string in = gateName + "$i";
    cGate *stationOut = station->gate(out.c_str(), link);
    cGate *stationIn = station->gate(in.c_str(), link);
    cGate *satelliteOut = sat->gate(out.c_str(), farGate);
    cGate *satelliteIn = sat->gate(in.c_str(), farGate);

    if (stationOut->isConnected() || satelliteOut->isConnected())
        throw cRuntimeError(
            "%s gate of %s or of %s is already connected",
            gateName.c_str(), station->getFullPath().c_str(), sat->getFullPath().c_str());

    double delay = rangeM / SPEED_OF_LIGHT;

    // the channels are installed and set up by connectTo() (the network is
    // initialized, like a connection made by INET's ScenarioManager)
    auto makeChannel = [&]() {
        auto *channel = cDatarateChannel::create("gsl");
        channel->setDatarate(gslDatarate);
        channel->setDelay(delay);
        return channel;
    };

    stationOut->connectTo(satelliteIn, makeChannel());
    satelliteOut->connectTo(stationIn, makeChannel());

    Link& l = links[link];

    l.toSatellite = check_and_cast<cDatarateChannel *>(stationOut->getChannel());
    l.fromSatellite = check_and_cast<cDatarateChannel *>(satelliteOut->getChannel());

    l.satellite = satellite;
    l.farGate = farGate;
    l.since = simTime();

    // the link style only once the channels are installed: a display string
    // change of a channel without a connection crashes Qtenv
    styleLink(link);
}

void GroundLinkController::collectLinks(std::vector<ProvidedLink>& result) const
{
    for (int i = 0; i < (int)links.size(); i++)
    {
        if (links[i].satellite < 0)
            continue;

        cModule *sat = satellites[links[i].satellite];
        std::string out = gateName + "$o";

        ProvidedLink link;
        link.kind = LinkKind::GSL;
        link.a = station;
        link.aOut = station->gate(out.c_str(), i);
        link.b = sat;
        link.bOut = sat->gate(out.c_str(), links[i].farGate);
        link.enabled = true;

        result.push_back(link);
    }
}

void GroundLinkController::styleLink(int link)
{
    Link& l = links[link];

    bool crossesSeam = mapseam::crossesSeam(
        stationMobility->getCurrentPosition(),
        satelliteMobilities[l.satellite]->getCurrentPosition(),
        mapWestEdge);

    for (cDatarateChannel *channel : {l.toSatellite, l.fromSatellite})
    {
        if (crossesSeam)
            seamStyle.apply(channel->getDisplayString());
        else
        {
            channel->getDisplayString().setTagArg("ls", 0, linkColor.c_str());
            channel->getDisplayString().setTagArg("ls", 1, "2");
            channel->getDisplayString().setTagArg("ls", 2, "solid");
        }
    }
}

void GroundLinkController::disconnectLink(int link)
{
    Link& l = links[link];

    if (l.satellite < 0)
        return;

    // disconnecting deletes the channels
    std::string out = gateName + "$o";
    station->gate(out.c_str(), link)->disconnect();
    satellites[l.satellite]->gate(out.c_str(), l.farGate)->disconnect();

    l.toSatellite = nullptr;
    l.fromSatellite = nullptr;
    l.farGate = -1;

    emit(linkDurationSignal, simTime() - l.since);

    l.satellite = -1;
}

void GroundLinkController::setDelays(int link, double rangeM)
{
    double delay = rangeM / SPEED_OF_LIGHT;

    links[link].toSatellite->setDelay(delay);
    links[link].fromSatellite->setDelay(delay);
}
