// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <omnetpp.h>

#include "GridTopologyImporter.h"

using namespace omnetpp;

//
// C++ class of the ConstellationNetwork NED network. Once the submodules and
// connections defined in NED are built, the grid importer wires the ISLs, so
// they are part of the network before it initializes, like NED connections:
// the satellites' PPP interfaces and the network configurator find them in
// place. (Links created during initialization are not set up yet when PPP
// learns about them, see GridTopologyImporter.)
//
class ConstellationNetwork : public cModule
{
  protected:
    virtual void doBuildInside() override
    {
        cModule::doBuildInside();

        auto importer = dynamic_cast<GridTopologyImporter *>(getSubmodule("gridImporter"));

        if (!importer)
            throw cRuntimeError("%s has no gridImporter submodule of type GridTopologyImporter",
                                getFullPath().c_str());

        importer->wireIsls();
    }
};

Define_Module(ConstellationNetwork);
