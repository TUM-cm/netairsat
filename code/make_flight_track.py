#!/usr/bin/env python3
# Copyright (C) 2026 Technical University of Munich
#
# SPDX-License-Identifier: LGPL-3.0-or-later
"""
Write a synthetic flight track for INET's GnssTrackMobility: the great circle
between two airports (on a sphere of the Earth's mean radius), with a
synthetic climb and descent and a cruise at constant altitude and speed.

    latitude,longitude,altitude,time      (deg, deg, m, s since takeoff)

The profile:
  - climb: from 0 m to the cruise altitude over --climb-distance along the
    route in --climb-time, in --climb-steps equal steps;
  - cruise: at the cruise altitude, a waypoint about every --spacing along
    the route, at --cruise-speed, or at the speed that makes the whole flight
    last --duration (e.g. a scheduled flight time);
  - descent: the climb in reverse, ending at the destination at 0 m.
GnssTrackMobility interpolates between the waypoints along the great circle.

Airports by IATA code (--from / --to): see AIRPORTS below, or give
"lat,lon" instead.

Run from the project root, e.g. the two tracks of the repository:
    python3 code/make_flight_track.py --from JFK --to FRA --cruise-speed 900 --out snapshots/jfk-fra-flight.csv
    python3 code/make_flight_track.py --from DOH --to JFK --duration 50400 --out snapshots/doh-jfk-flight.csv
"""

import argparse
import math

EARTH_RADIUS_KM = 6371.0

# the airports' published reference points (deg)
AIRPORTS = {
    "DOH": (25.2731, 51.6081),     # Doha Hamad
    "JFK": (40.6413, -73.7781),    # New York JFK
    "FRA": (50.0379, 8.5622),      # Frankfurt
}


def position(text):
    code = text.upper()
    if code in AIRPORTS:
        return code, AIRPORTS[code]
    try:
        lat, lon = (float(v) for v in text.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError(f"{text}: neither a known airport ({', '.join(AIRPORTS)}) nor 'lat,lon'")
    return text, (lat, lon)


def to_vector(lat, lon):
    phi, lam = math.radians(lat), math.radians(lon)
    return (math.cos(phi) * math.cos(lam), math.cos(phi) * math.sin(lam), math.sin(phi))


def to_lat_lon(v):
    x, y, z = v
    return math.degrees(math.atan2(z, math.hypot(x, y))), math.degrees(math.atan2(y, x))


def great_circle(a, b):
    """The central angle between a and b (rad), and a function giving the
    point at a fraction f of the way (slerp)."""
    va, vb = to_vector(*a), to_vector(*b)
    dot = max(-1.0, min(1.0, sum(p * q for p, q in zip(va, vb))))
    angle = math.acos(dot)

    def at(f):
        if angle == 0:
            return a
        s = math.sin(angle)
        wa, wb = math.sin((1 - f) * angle) / s, math.sin(f * angle) / s
        return to_lat_lon(tuple(wa * p + wb * q for p, q in zip(va, vb)))

    return angle, at


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--from", dest="origin", type=position, required=True, help="IATA code or 'lat,lon'")
    parser.add_argument("--to", dest="destination", type=position, required=True, help="IATA code or 'lat,lon'")
    speed = parser.add_mutually_exclusive_group(required=True)
    speed.add_argument("--cruise-speed", type=float, help="cruise ground speed, km/h")
    speed.add_argument("--duration", type=float, help="the whole flight, takeoff to landing, s")
    parser.add_argument("--cruise-altitude", type=float, default=11000.0, help="m (default: 11000)")
    parser.add_argument("--climb-distance", type=float, default=220.0, help="km along the route (default: 220)")
    parser.add_argument("--climb-time", type=float, default=1800.0, help="s (default: 1800)")
    parser.add_argument("--climb-steps", type=int, default=5, help="waypoints of the climb and of the descent (default: 5)")
    parser.add_argument("--spacing", type=float, default=250.0, help="about this many km between cruise waypoints (default: 250)")
    parser.add_argument("--out", required=True, help="the CSV file to write")
    args = parser.parse_args()

    (name_a, a), (name_b, b) = args.origin, args.destination
    angle, at = great_circle(a, b)
    length = angle * EARTH_RADIUS_KM
    cruise_length = length - 2 * args.climb_distance

    if cruise_length <= 0:
        parser.error(f"the route ({length:.0f} km) is shorter than climb and descent")

    if args.duration is not None:
        cruise_time = args.duration - 2 * args.climb_time
        if cruise_time <= 0:
            parser.error("--duration is shorter than climb and descent")
        cruise_speed = cruise_length / (cruise_time / 3600.0)
    else:
        cruise_speed = args.cruise_speed
        cruise_time = cruise_length / cruise_speed * 3600.0

    # (distance along the route in km, altitude in m, time in s)
    points = []
    steps = args.climb_steps
    for i in range(steps + 1):
        points.append((i * args.climb_distance / steps, i * args.cruise_altitude / steps, i * args.climb_time / steps))

    segments = max(1, round(cruise_length / args.spacing))
    for i in range(1, segments + 1):
        points.append((args.climb_distance + i * cruise_length / segments, args.cruise_altitude,
                       args.climb_time + i * cruise_time / segments))

    descent_start = args.climb_time + cruise_time
    for i in range(1, steps + 1):
        points.append((length - args.climb_distance + i * args.climb_distance / steps,
                       args.cruise_altitude * (steps - i) / steps,
                       descent_start + i * args.climb_time / steps))

    total = descent_start + args.climb_time

    with open(args.out, "w") as f:
        f.write(f"# {name_a} -> {name_b}, synthetic: the great circle from {name_a} to {name_b} ({length:,.0f} km), "
                f"a waypoint every ~{cruise_length / segments:.0f} km\n")
        f.write(f"# takeoff = t 0 s, landing = t {total:.0f} s ({total / 3600:.2f} h); climb and descent synthetic: "
                f"0 <-> {args.cruise_altitude:,.0f} m over\n")
        f.write(f"# {args.climb_distance:.0f} km in {args.climb_time / 60:.0f} min each, cruise at "
                f"{args.cruise_altitude:,.0f} m with {cruise_speed:.0f} km/h ground speed\n")
        f.write("# columns: latitude [deg], longitude [deg], altitude [m], time [s since takeoff]\n")
        f.write("latitude,longitude,altitude,time\n")
        for distance, altitude, time in points:
            lat, lon = at(distance / length)
            f.write(f"{lat:.4f},{lon:.4f},{altitude:.0f},{time:.0f}\n")

    print(f"wrote {args.out}: {length:,.0f} km, {len(points)} waypoints, landing at t = {total:.0f} s, "
          f"cruise {cruise_speed:.0f} km/h")


if __name__ == "__main__":
    main()
