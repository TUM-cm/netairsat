// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// MapSeam.h

#ifndef __NETAIRSAT_MAPSEAM_H
#define __NETAIRSAT_MAPSEAM_H

#include <omnetpp.h>

#include <cmath>
#include <string>

#include "inet/common/geometry/common/Coord.h"

//
// Links drawn across the whole world map. The map is equirectangular, with
// its west edge (the seam) at the map visualizer's minLongitude, and Qtenv
// draws a link as a straight line between the two nodes' icons. A link whose
// shorter path crosses the seam is therefore drawn across the whole map:
// exactly when the two endpoints are more than half the map (180 degrees of
// longitude) apart on it. Such links are given a faint style, so they don't
// obscure the rest of the constellation.
//
namespace mapseam {

// the map's west edge in degrees: minLongitude of the map visualizer module,
// -180 if there is none
inline double westEdge(omnetpp::cModule *map)
{
    if (map && map->hasPar("minLongitude"))
        return map->par("minLongitude").doubleValue();

    return -180.0;
}

// whether the line between two positions (scene coordinates, WGS84/ECEF) is
// drawn across the whole map
inline bool crossesSeam(const inet::Coord& a, const inet::Coord& b, double westEdgeDeg)
{
    auto mapX = [westEdgeDeg](const inet::Coord& p) {
        double longitude = std::atan2(p.y, p.x) * 180.0 / M_PI;
        double x = std::fmod(longitude - westEdgeDeg, 360.0);
        return x < 0 ? x + 360.0 : x;
    };

    return std::fabs(mapX(a) - mapX(b)) > 180.0;
}

// the faint style of such a link (a connection's "ls" tag: color, width, style)
struct FaintStyle
{
    std::string color = "#c8c8c8";
    int width = 2;
    std::string style = "da";

    void apply(omnetpp::cDisplayString& displayString) const
    {
        displayString.setTagArg("ls", 0, color.c_str());
        displayString.setTagArg("ls", 1, std::to_string(width).c_str());
        displayString.setTagArg("ls", 2, style.c_str());
    }
};

} // namespace mapseam

#endif
