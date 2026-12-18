// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "OracleNeighbourView.h"

#include "inet/common/InitStages.h"
#include "inet/networklayer/common/NetworkInterface.h"
#include "inet/queueing/contract/IPacketQueue.h"

Define_Module(OracleNeighbourView);

int OracleNeighbourView::numInitStages() const
{
    return inet::NUM_INIT_STAGES;
}

void OracleNeighbourView::initialize(int stage)
{
    // the LinkStateService knows the nodes from INITSTAGE_LAST on; the view
    // looks its node up on the first query
    if (stage != inet::INITSTAGE_LAST)
        return;

    cModule *module = findModuleByPath(par("linkStateModule").stringValue());
    linkState = dynamic_cast<IGlobalLinkView *>(module);

    if (!linkState)
        throw cRuntimeError("'%s' is not a LinkStateService (linkStateModule)", par("linkStateModule").stringValue());
}

void OracleNeighbourView::handleMessage(cMessage *msg)
{
    throw cRuntimeError("OracleNeighbourView receives no messages");
}

void OracleNeighbourView::checkReady() const
{
    if (!linkState)
        throw cRuntimeError("%s is used before initialization", getFullPath().c_str());

    if (node < 0)
    {
        int index = linkState->findNode(getParentModule());

        if (index < 0)
            throw cRuntimeError("%s: its node is not in the link state view", getFullPath().c_str());

        const_cast<OracleNeighbourView *>(this)->node = index;
    }
}

const NodeInfo& OracleNeighbourView::getSelf() const
{
    checkReady();
    return linkState->getNode(node);
}

inet::Coord OracleNeighbourView::getPosition() const
{
    checkReady();
    return linkState->getPosition(node);
}

inet::Coord OracleNeighbourView::getVelocity() const
{
    checkReady();
    return linkState->getVelocity(node);
}

std::vector<Neighbour> OracleNeighbourView::getNeighbours() const
{
    checkReady();

    std::vector<Neighbour> neighbours;
    inet::Coord own = linkState->getPosition(node);
    const auto& links = linkState->getLinks();

    for (int linkId : linkState->getLinksOf(node))
    {
        const LinkInfo& link = links[linkId];
        const NodeInfo& peer = linkState->getNode(link.other(node));

        Neighbour n;
        n.node = peer.index;
        n.role = peer.role;
        n.linkId = linkId;
        n.kind = link.kind;
        n.interfaceId = link.interfaceAt(node);
        n.position = linkState->getPosition(peer.index);
        n.velocity = linkState->getVelocity(peer.index);
        n.lengthM = (n.position - own).length();
        n.up = link.enabled;
        n.draining = link.draining;

        if (peer.isTerminal())
        {
            n.terminalIndex = peer.roleIndex;
            n.mode = peer.mode;
            n.prefixes = peer.prefixes;
        }

        neighbours.push_back(n);
    }

    return neighbours;
}

int OracleNeighbourView::getQueueLength(int interfaceId) const
{
    checkReady();

    inet::NetworkInterface *ie = linkState->getNode(node).interfaces->findInterfaceById(interfaceId);

    if (!ie)
        return -1;

    for (cModule::SubmoduleIterator it(ie); !it.end(); ++it)
        if (auto queue = dynamic_cast<inet::queueing::IPacketQueue *>(*it))
            return queue->getNumPackets();

    return -1;
}
