// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// ProbeLog.h

#ifndef __NETAIRSAT_PROBELOG_H
#define __NETAIRSAT_PROBELOG_H

#include <omnetpp.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace omnetpp;

//
// The findings of a probe run (simulations/probes/README.md): every line goes
// to the module's log and is appended to a plain text file (the modules'
// logFile parameter), prefixed with the simulation time and the module, so a
// run's findings can be read without Cmdenv's log settings.
//
class ProbeLog
{
  protected:
    std::string fileName;
    cComponent *owner = nullptr;

  public:
    // truncate: start a new file (the monitor does, at initialization)
    void open(cComponent *owner, const char *fileName, bool truncate)
    {
        this->owner = owner;
        this->fileName = fileName ? fileName : "";

        if (this->fileName.empty())
            return;

        std::filesystem::path parent = std::filesystem::path(this->fileName).parent_path();

        if (!parent.empty())
        {
            std::error_code ignored;
            std::filesystem::create_directories(parent, ignored);
        }

        if (truncate)
            std::ofstream out(this->fileName, std::ios::trunc);
    }

    void line(const std::string& text) const
    {
        std::string full = "t=" + simTime().str() + " " + owner->getFullPath() + ": " + text;

        EV_INFO << full << endl;

        if (fileName.empty())
            return;

        std::ofstream out(fileName, std::ios::app);
        out << full << "\n";
    }
};

namespace probes {

// the network node (a direct submodule of the network) a module is part of
inline cModule *nodeOf(cModule *module)
{
    cModule *network = getSimulation()->getSystemModule();

    while (module && module->getParentModule() != network)
        module = module->getParentModule();

    return module;
}

// a packet's name without its sequence number and replica mark, e.g.
// "UdpBasicAppData-12#copy1" -> "UdpBasicAppData", "ping3" -> "ping"
inline std::string baseName(const char *name)
{
    std::string s = name ? name : "";

    size_t mark = s.find('#');

    if (mark != std::string::npos)
        s.erase(mark);

    size_t end = s.size();

    while (end > 0 && isdigit((unsigned char)s[end - 1]))
        end--;

    if (end > 0 && end < s.size() && s[end - 1] == '-')
        end--;

    return end > 0 ? s.substr(0, end) : s;
}

} // namespace probes

#endif
