// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later

// LineOfSight.h

#ifndef __NETAIRSAT_LINEOFSIGHT_H
#define __NETAIRSAT_LINEOFSIGHT_H

#include "inet/common/geometry/common/Coord.h"

//
// Whether two nodes in orbit (or one on the ground) see each other past the
// Earth: the straight line between them must stay above the Earth's surface
// plus an atmosphere altitude. Used by the topology builder for the ISLs and
// by the ground link controller for the links of user satellites. The Earth is
// a sphere of the WGS84 equatorial radius.
//
namespace lineofsight {

static const double EARTH_RADIUS = 6378137.0;

// whether the segment between p and q (scene coordinates, WGS84/ECEF) stays
// above EARTH_RADIUS + atmosphereAltitude; false for two equal positions
inline bool clearsEarth(const inet::Coord& p, const inet::Coord& q, double atmosphereAltitude)
{
    // distance of the line through both points from the Earth's center:
    // |p x q| / |p - q|; when the closest point of that line lies outside
    // the segment between them, the closer point is the closest one
    inet::Coord d = q - p;
    double length2 = d * d;

    if (length2 <= 0.0)
        return false;

    double t = -(p * d) / length2;          // closest point p + t d of the line
    double closest;

    if (t <= 0.0)
        closest = p.length();
    else if (t >= 1.0)
        closest = q.length();
    else
        closest = (p + d * t).length();

    return closest > EARTH_RADIUS + atmosphereAltitude;
}

} // namespace lineofsight

#endif
