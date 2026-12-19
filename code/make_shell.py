#!/usr/bin/env python3
# Copyright (C) 2026 Technical University of Munich
#
# SPDX-License-Identifier: LGPL-3.0-or-later
"""
Generate INET-ready shells of a satellite constellation from a snapshot.

The shells, their satellites and each satellite's grid position (orbit, slot)
come from the irregular-constellations tool
(vendor/irregular-constellations, run unmodified as a separate program); this
script only prepares its inputs and turns its output into files the
simulation reads. Per constellation (a CelesTrak group, e.g. starlink, kuiper,
iridium-NEXT) and shell:

    simulations/shells/<date>/<group>/<alt>_<inc>/sats.tle   TLE entries flown by SatelliteMobility
    simulations/shells/<date>/<group>/<alt>_<inc>/grid.json  grid positions + the irregular-constellations tool's hexGrid links
    simulations/shells/<date>/<group>/<alt>_<inc>/shell.ini  [Config <Name>_<yyyymmdd>_<alt>_<inc>]
    simulations/shells/<date>/<group>/README.md              what was generated
    simulations/shells/shells.ini                            includes every generated shell.ini

A snapshot folder holds hand-downloaded files (see snapshots/README.md): one
CelesTrak JSON file per constellation, <group>.json, and the GCAT catalogues
satcat.tsv and satcat100k.tsv, shared by all constellations. The TLE lines are
generated from <group>.json, so the simulation and the irregular-constellations
tool use the same element sets.

Usage:
    python3 code/make_shell.py snapshots/2026-09-30 --list
    python3 code/make_shell.py snapshots/2026-09-30 --shell 463_53
    python3 code/make_shell.py snapshots/2026-09-30 --all
    python3 code/make_shell.py snapshots/2026-09-30 --constellation kuiper --all

The irregular-constellations tool's output is cached in
<snapshot>/artifact-<group>/; --rerun runs it again. See docs/design.md for
the design.
"""

import argparse
import csv
import json
import math
import os
import re
import shutil
import subprocess
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VENDOR = ROOT / "vendor" / "irregular-constellations"
SHELLS = ROOT / "simulations" / "shells"

# where the irregular-constellations tool reads its inputs (fixed paths inside
# the submodule; the elements file is named after Starlink, but any CelesTrak
# group works)
VENDOR_ELEMENTS = VENDOR / "data" / "CelesTrak" / "starlink.json"
VENDOR_SATCAT = VENDOR / "data" / "SatCat" / "satcat.tsv"

ELEMENT_KEYS = {
    "OBJECT_NAME", "OBJECT_ID", "EPOCH", "MEAN_MOTION", "ECCENTRICITY",
    "INCLINATION", "RA_OF_ASC_NODE", "ARG_OF_PERICENTER", "MEAN_ANOMALY",
    "EPHEMERIS_TYPE", "CLASSIFICATION_TYPE", "NORAD_CAT_ID", "ELEMENT_SET_NO",
    "REV_AT_EPOCH", "BSTAR", "MEAN_MOTION_DOT", "MEAN_MOTION_DDOT",
}


def fail(message):
    sys.exit("error: " + message)


class Constellation:
    """A constellation, identified by its CelesTrak group name."""

    def __init__(self, group):
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_-]*", group):
            fail("--constellation expects a CelesTrak group name such as starlink or iridium-NEXT")
        self.group = group
        # e.g. "Starlink", "Iridium-NEXT"
        self.name = group[0].upper() + group[1:]
        # config name prefix, e.g. "Starlink", "Iridium_NEXT"
        self.prefix = re.sub(r"[^A-Za-z0-9]", "_", self.name)
        self.elements_file = group + ".json"
        self.tle_file = group + ".tle"           # optional, only for a cross-check


# ---------------------------------------------------------------------------
# TLE generation from CelesTrak's JSON (OMM) element sets
#
# The formats: T. S. Kelso, "A New Way to Obtain GP Data (aka TLEs)",
# CelesTrak (https://celestrak.org/NORAD/documentation/gp-data-formats.php),
# for the TLE and the JSON of the OMM keywords (CCSDS 502.0-B-3, Orbit Data
# Messages); Alpha-5: Space-Track.org, Help Documentation
# (https://www.space-track.org/documentation#tle-alpha5).
#
# Tested against CelesTrak's own TLE download of the same element sets
# (snapshot 2026-09-30): identical character by
# character except, rarely, the last digit of BSTAR.
# ---------------------------------------------------------------------------

ALPHA5 = "ABCDEFGHJKLMNPQRSTUVWXYZ"  # Alpha-5 letters, I and O are not used (Space-Track)


def tle_catalog_number(number):
    if number < 100000:
        return "%05d" % number
    if number > 339999:
        raise ValueError("catalog number %d is beyond Alpha-5" % number)
    return ALPHA5[number // 10000 - 10] + "%04d" % (number % 10000)


def tle_exponent_field(value):
    """Implied-decimal exponent field, e.g. 0.00025884 -> ' 25884-3'."""
    if value == 0:
        return " 00000+0"
    sign = "-" if value < 0 else " "
    value = abs(value)
    exponent = math.floor(math.log10(value)) + 1   # value = 0.mmmmm * 10^exponent
    mantissa = round(value / 10 ** exponent * 1e5)
    if mantissa >= 100000:                         # rounding overflow
        mantissa //= 10
        exponent += 1
    return "%s%05d%s%d" % (sign, mantissa, "-" if exponent < 0 else "+", abs(exponent))


def tle_mean_motion_dot(value):
    return ("%.8f" % value).replace("0.", ".", 1).rjust(10)


def tle_checksum(line):
    return sum(int(c) if c.isdigit() else (1 if c == "-" else 0) for c in line) % 10


def to_tle(element):
    """The three TLE lines (name, line 1, line 2) of a CelesTrak JSON element set."""
    epoch = datetime.fromisoformat(element["EPOCH"])
    day_of_year = (epoch - datetime(epoch.year, 1, 1)).total_seconds() / 86400.0 + 1
    year, launch = element["OBJECT_ID"].split("-")
    catalog = tle_catalog_number(element["NORAD_CAT_ID"])

    line1 = "1 %s%s %s %02d%012.8f %s %s %s %d %s" % (
        catalog, element["CLASSIFICATION_TYPE"], (year[2:] + launch).ljust(8),
        epoch.year % 100, day_of_year,
        tle_mean_motion_dot(element["MEAN_MOTION_DOT"]),
        tle_exponent_field(element["MEAN_MOTION_DDOT"]),
        tle_exponent_field(element["BSTAR"]),
        element["EPHEMERIS_TYPE"], ("%d" % (element["ELEMENT_SET_NO"] % 10000)).rjust(4))

    # CelesTrak truncates the eccentricity to 7 digits; the extra digits of
    # "%.10f" absorb binary representation noise such as 0.00039679999
    eccentricity = ("%.10f" % element["ECCENTRICITY"])[2:9]
    line2 = "2 %s %8.4f %8.4f %s %8.4f %8.4f %11.8f%5d" % (
        catalog, element["INCLINATION"], element["RA_OF_ASC_NODE"], eccentricity,
        element["ARG_OF_PERICENTER"], element["MEAN_ANOMALY"], element["MEAN_MOTION"],
        element["REV_AT_EPOCH"] % 100000)

    line1 += str(tle_checksum(line1))
    line2 += str(tle_checksum(line2))
    return element["OBJECT_NAME"].ljust(24), line1, line2


# ---------------------------------------------------------------------------
# snapshot inputs
# ---------------------------------------------------------------------------

class Catalogue:
    """A GCAT catalogue file: its header and data lines, indexed by designator."""

    def __init__(self, path):
        with open(path, newline="") as f:
            lines = f.read().splitlines()
        if not lines or not lines[0].startswith("#JCAT"):
            fail("%s: not a GCAT catalogue (no #JCAT header line)" % path)
        self.header = lines[0]
        self.columns = lines[0].lstrip("#").split("\t")
        self.updated = next((l[len("# Updated"):].strip() for l in lines[1:] if l.startswith("# Updated")), "unknown")
        self.data = [l for l in lines[1:] if l and not l.startswith("#")]

        piece = self.columns.index("Piece")
        status = self.columns.index("Type")
        self.status = {}
        for line in self.data:
            fields = line.split("\t")
            sat_type = fields[status] if len(fields) > status else ""
            # byte 8 of the Type field: 'O' = active in operational orbit
            self.status[fields[piece].strip()] = sat_type[7] if len(sat_type) > 7 else " "


def load_snapshot(snapshot, constellation):
    """Check the input files, report on them, and return the element sets by designator."""
    elements_file = constellation.elements_file
    for name in (elements_file, "satcat.tsv", "satcat100k.tsv"):
        if not (snapshot / name).is_file():
            fail("%s is missing (see snapshots/README.md)" % (snapshot / name))

    try:
        elements = json.load(open(snapshot / elements_file))
    except json.JSONDecodeError as e:
        fail("%s is not valid JSON: %s" % (elements_file, e))
    if not isinstance(elements, list) or not elements:
        fail("%s holds no element sets" % elements_file)
    missing_keys = ELEMENT_KEYS - set(elements[0])
    if missing_keys:
        fail("%s lacks the fields %s, is it CelesTrak's FORMAT=json?" % (elements_file, sorted(missing_keys)))

    by_designator = {}
    for element in elements:
        designator = element.get("OBJECT_ID")
        if not designator:
            continue
        if designator in by_designator:
            fail("%s lists %s twice" % (elements_file, designator))
        by_designator[designator] = element

    main = Catalogue(snapshot / "satcat.tsv")
    extra = Catalogue(snapshot / "satcat100k.tsv")
    if main.columns != extra.columns:
        fail("satcat.tsv and satcat100k.tsv have different columns")

    status = dict(main.status)
    status.update(extra.status)
    unlisted = sorted(d for d in by_designator if d not in status)
    operational = sum(1 for d in by_designator if status.get(d) == "O")
    newest = max(element["EPOCH"] for element in elements)

    print("snapshot %s, constellation %s" % (snapshot, constellation.name))
    print("  %-14s: %d element sets (%d without designator), newest epoch %s"
          % (elements_file, len(elements), len(elements) - len(by_designator), newest))
    print("  catalogues    : updated %s / %s, %d of the satellites operational"
          % (main.updated, extra.updated, operational))
    if unlisted:
        print("  warning: %d satellites are not in the catalogues (launched after their last update?),"
              " the irregular-constellations tool drops them: %s%s"
              % (len(unlisted), ", ".join(unlisted[:5]), " ..." if len(unlisted) > 5 else ""))
    if operational == 0:
        fail("no satellite of %s is flagged operational in the catalogues, the irregular-constellations tool would find no shell"
             % elements_file)

    summary = {
        "element_sets": len(elements),
        "newest_epoch": newest,
        "catalogues_updated": (main.updated, extra.updated),
        "operational": operational,
        "unlisted": len(unlisted),
    }

    return by_designator, main, extra, summary


# ---------------------------------------------------------------------------
# running the irregular-constellations tool
# ---------------------------------------------------------------------------

def find_cargo(requested):
    for candidate in (requested, shutil.which("cargo"), str(Path.home() / ".cargo" / "bin" / "cargo")):
        if candidate and Path(candidate).is_file() and os.access(candidate, os.X_OK):
            return candidate
    fail("cargo not found: install a Rust toolchain (https://rustup.rs) or pass --cargo PATH")


def artifact_output(snapshot, constellation):
    out = snapshot / ("artifact-" + constellation.group)
    # output cached before constellations were supported: Starlink's, in artifact/
    old = snapshot / "artifact"
    if constellation.group == "starlink" and old.is_dir() and not out.exists():
        old.rename(out)
        print("moved the cached Starlink output %s to %s" % (old.name, out.name))
    return out


def run_artifact(snapshot, constellation, main, extra, cargo, rerun):
    """Run the irregular-constellations tool on the snapshot, caching its
    output in <snapshot>/artifact-<group>/."""
    out = artifact_output(snapshot, constellation)
    if (out / "irregularities.csv").is_file() and (out / "networks").is_dir() and not rerun:
        return out

    if not (VENDOR / "Cargo.toml").is_file():
        fail("%s is missing, set up the submodule first" % VENDOR)
    cargo = find_cargo(cargo)

    # the irregular-constellations tool reads its inputs from fixed paths
    # inside the submodule: back the originals up, put the snapshot in place, and always restore
    backup = snapshot / "artifact-original-data"
    if backup.is_dir():
        print("restoring the submodule's data left over from an interrupted run")
        restore_vendor_data(backup)
    backup.mkdir()
    shutil.copy2(VENDOR_ELEMENTS, backup / "starlink.json")
    shutil.copy2(VENDOR_SATCAT, backup / "satcat.tsv")

    try:
        shutil.copy2(snapshot / constellation.elements_file, VENDOR_ELEMENTS)
        with open(VENDOR_SATCAT, "w", newline="") as f:
            f.write(main.header + "\n")
            for line in main.data + extra.data:
                f.write(line + "\n")

        if out.exists():
            shutil.rmtree(out)
        print("running irregular-constellations on %s (%s run --release) ..."
              % (constellation.elements_file, cargo), flush=True)
        result = subprocess.run([cargo, "run", "--release", "--", "--out", str(out.resolve())], cwd=VENDOR)
        if result.returncode != 0:
            fail("irregular-constellations failed (exit code %d)" % result.returncode)
    finally:
        restore_vendor_data(backup)

    return out


def restore_vendor_data(backup):
    shutil.copy2(backup / "starlink.json", VENDOR_ELEMENTS)
    shutil.copy2(backup / "satcat.tsv", VENDOR_SATCAT)
    shutil.rmtree(backup)


def read_shells(out):
    with open(out / "irregularities.csv", newline="") as f:
        return list(csv.DictReader(f))


def list_shells(out):
    print()
    print("%-8s %5s %8s %8s %16s %20s %8s %22s" % (
        "--shell", "id", "alt km", "inc deg", "orbit spacing", "orbits in/mis/miss",
        "sat sp.", "satellites in/mis/miss"))
    for row in read_shells(out):
        print("%-8s %5s %8s %8s %16s %20s %8s %22s" % (
            "%s_%s" % (row["altitude_km"], row["inclination_deg"]), row["shell"],
            row["altitude_km"], row["inclination_deg"], row["orbit_spacing_deg"],
            "%s/%s/%s" % (row["orbits_in_place"], row["orbits_misaligned"], row["orbits_missing"]),
            row["satellite_spacing_deg"],
            "%s/%s/%s" % (row["satellites_in_place"], row["satellites_misaligned"], row["satellites_missing"])))


# ---------------------------------------------------------------------------
# generating a shell
# ---------------------------------------------------------------------------

def config_name(constellation, date, key):
    return "%s_%s_%s" % (constellation.prefix, date.replace("-", ""), key)


def make_shell(snapshot, constellation, out, key, elements):
    try:
        altitude, inclination = (int(x) for x in key.split("_"))
    except ValueError:
        fail("--shell expects <altitude>_<inclination>, e.g. 463_53")

    rows = [r for r in read_shells(out)
            if int(r["altitude_km"]) == altitude and int(r["inclination_deg"]) == inclination]
    if not rows:
        fail("no shell %s in this snapshot (see --list)" % key)
    row = rows[0]

    network = out / "networks" / ("shell_%s_%d_%d_naive.json" % (row["shell"], altitude, inclination))
    graph = json.load(open(network))

    # the grid: one row per in-place or missing orbit (the irregular-constellations
    # tool keeps placeholder rows for missing orbits), one column per ideal slot
    orbits = int(row["orbits_in_place"]) + int(row["orbits_missing"])
    slots = round(360.0 / float(row["satellite_spacing_deg"]))

    nodes = graph["nodes"]
    if any(node.get("synthetic") for node in nodes):
        fail("%s holds synthetic satellites, expected the naive variant" % network.name)

    occupied = set()
    for node in nodes:
        position = (node["orbit"], node["slot"])
        if not (0 <= node["orbit"] < orbits and 0 <= node["slot"] < slots):
            fail("%s at orbit %d slot %d is outside the %d x %d grid" % ((node["id"],) + position + (orbits, slots)))
        if position in occupied:
            fail("two satellites at orbit %d slot %d" % position)
        occupied.add(position)
        if node["id"] not in elements:
            fail("%s is in the irregular-constellations tool's graph but not in %s" % (node["id"], constellation.elements_file))

    # sat[i] flies entry i of sats.tle: number the satellites in grid order
    nodes.sort(key=lambda node: (node["orbit"], node["slot"]))
    index = {node["id"]: i for i, node in enumerate(nodes)}

    # the irregular-constellations tool's hexGrid, which the simulation wires as
    # it is: the links of its naive variant, and the links its patched variant adds (the same
    # satellites, plus links bridging runs of empty slots within an orbit)
    hexgrid_links = []
    for link in graph["links"]:
        a, b = sorted((index[link["source"]], index[link["target"]]))
        hexgrid_links.append({"a": a, "b": b, "kind": link["kind"], "length_km": link["length_km"]})
    hexgrid_links.sort(key=lambda link: (link["a"], link["b"]))

    patched = json.load(open(network.with_name(network.name.replace("_naive.json", "_patched.json"))))
    hexgrid_patch_links = []
    for link in patched["links"]:
        if link["kind"] != "patch":
            continue
        a, b = sorted((index[link["source"]], index[link["target"]]))
        hexgrid_patch_links.append({"a": a, "b": b, "kind": link["kind"], "length_km": link["length_km"]})
    hexgrid_patch_links.sort(key=lambda link: (link["a"], link["b"]))

    epoch = datetime.fromisoformat(graph["graph"]["epoch"])
    epoch_iso = epoch.isoformat() + "Z"

    date = snapshot.name
    target = SHELLS / date / constellation.group / key
    target.mkdir(parents=True, exist_ok=True)

    tle = [to_tle(elements[node["id"]]) for node in nodes]
    with open(target / "sats.tle", "w") as f:
        for lines in tle:
            f.write("\n".join(lines) + "\n")

    grid = {
        "generator": "code/make_shell.py",
        "snapshot": date,
        "constellation": constellation.group,
        "shell": {
            "id": int(row["shell"]),
            "altitude_km": altitude,
            "inclination_deg": inclination,
            "orbit_spacing_deg": row["orbit_spacing_deg"],
            "satellite_spacing_deg": float(row["satellite_spacing_deg"]),
        },
        "epoch": epoch_iso,
        "orbits": orbits,
        "slots": slots,
        "satellites": [
            {
                "index": i,
                "designator": node["id"],
                "name": elements[node["id"]]["OBJECT_NAME"],
                "catalog_number": elements[node["id"]]["NORAD_CAT_ID"],
                "orbit": node["orbit"],
                "slot": node["slot"],
            }
            for i, node in enumerate(nodes)
        ],
        "hexgrid_links": hexgrid_links,
        "hexgrid_patch_links": hexgrid_patch_links,
    }
    with open(target / "grid.json", "w") as f:
        json.dump(grid, f, indent=1)
        f.write("\n")

    config = config_name(constellation, date, key)
    with open(target / "shell.ini", "w") as f:
        f.write("# Generated by code/make_shell.py from snapshots/%s/%s, do not edit:\n"
                % (date, constellation.elements_file))
        f.write("# re-run the generator instead. Paths resolve relative to this file.\n")
        if not hexgrid_links:
            f.write("#\n")
            f.write("# Note: the irregular-constellations tool's hexGrid has no links for this\n")
            f.write("# shell (it gives laser terminals only to Starlink buses), so the hexGrid\n")
            f.write("# and hexGridPatched runs have no ISLs: run the plusGrid variant (-r 2).\n")
        f.write("[Config %s]\n" % config)
        f.write("extends = ShellBase\n")
        f.write('description = "%s shell %d km / %d deg, snapshot %s: %d satellites on a %d x %d grid"\n'
                % (constellation.name, altitude, inclination, date, len(nodes), orbits, slots))
        f.write("*.numSatellites = %d\n" % len(nodes))
        f.write('*.sat[*].mobility.tleData = readFile(absFilePath("sats.tle"))\n')
        f.write('**.epoch = "%s"\n' % epoch_iso)
        f.write('*.gridImporter.grid = readJSON(absFilePath("grid.json"))\n')

    update_shells_ini()

    alpha5 = sum(1 for node in nodes if elements[node["id"]]["NORAD_CAT_ID"] >= 100000)
    print()
    print("shell %s (irregular-constellations shell %s): %d satellites on a %d x %d grid (%d slots empty), hexGrid: %d links + %d patches"
          % (key, row["shell"], len(nodes), orbits, slots, orbits * slots - len(nodes), len(hexgrid_links),
             len(hexgrid_patch_links)))
    print("  %d satellites with Alpha-5 catalog numbers, %d without laser terminals in the irregular-constellations tool's graph"
          % (alpha5, sum(1 for node in nodes if node.get("isl_terminals") == 0)))
    print("  epoch %s, config [Config %s]" % (epoch_iso, config))
    if not hexgrid_links:
        print("  note: the irregular-constellations tool's hexGrid has no links (no laser terminals there),"
              " only the plusGrid run (-r 2) has ISLs")
    print("  written to %s" % target.relative_to(ROOT))

    compare_with_downloaded_tle(snapshot, constellation, tle)


def compare_with_downloaded_tle(snapshot, constellation, tle):
    """Optional cross-check against a TLE download kept in the snapshot folder."""
    path = snapshot / constellation.tle_file
    if not path.is_file():
        return
    lines = [l.rstrip("\n") for l in open(path) if l.strip()]
    downloaded = {lines[i + 1][9:17].strip(): (lines[i + 1], lines[i + 2]) for i in range(0, len(lines) - 2, 3)}

    compared = identical = bstar_only = 0
    for name, line1, line2 in tle:
        reference = downloaded.get(line1[9:17].strip())
        if reference is None or reference[0][18:32] != line1[18:32]:
            continue                       # not in the download, or a different element set
        compared += 1
        if reference == (line1, line2):
            identical += 1
        elif reference[1] == line2 and reference[0][:58] == line1[:58] and reference[0][59:68] == line1[59:68]:
            bstar_only += 1                # last BSTAR mantissa digit (column 59) and so the checksum differ
    print("  cross-check with %s: %d of %d comparable entries identical, %d differ only in the last BSTAR digit"
          % (constellation.tle_file, identical, compared, bstar_only))


EARTH_RADIUS_KM = 6378.137
ATMOSPHERE_KM = 100.0      # as GridTopologyImporter and the irregular-constellations tool


def shell_grid(out, row):
    """The shell's grid: (orbit rows, slots per orbit, {(orbit, slot): designator},
    {designator: position in km at the epoch}, epoch)."""
    network = out / "networks" / ("shell_%s_%s_%s_naive.json" % (row["shell"], row["altitude_km"], row["inclination_deg"]))
    graph = json.load(open(network))
    orbits = int(row["orbits_in_place"]) + int(row["orbits_missing"])
    slots = round(360.0 / float(row["satellite_spacing_deg"]))
    cells = {(node["orbit"], node["slot"]): node["id"] for node in graph["nodes"]}
    positions = {}
    for node in graph["nodes"]:
        r = EARTH_RADIUS_KM + node["altitude_km"]
        lat, lon = math.radians(node["lat_deg"]), math.radians(node["lon_deg"])
        positions[node["id"]] = (r * math.cos(lat) * math.cos(lon), r * math.cos(lat) * math.sin(lon), r * math.sin(lat))
    return orbits, slots, cells, positions, graph["graph"]["epoch"]


def above_atmosphere(p, q):
    """Whether the segment between two positions (km) stays above the
    atmosphere, as GridTopologyImporter checks it (spherical Earth)."""
    d = [q[i] - p[i] for i in range(3)]
    length2 = sum(x * x for x in d)
    if length2 <= 0:
        return False
    t = min(1.0, max(0.0, -sum(p[i] * d[i] for i in range(3)) / length2))
    closest = math.sqrt(sum((p[i] + d[i] * t) ** 2 for i in range(3)))
    return closest > EARTH_RADIUS_KM + ATMOSPHERE_KM


def link_stats(links, satellites):
    """(number of links, mean links per satellite, satellites without any) of
    a set of links (frozensets of two designators) over the given satellites."""
    degree = {designator: 0 for designator in satellites}
    for link in links:
        for designator in link:
            degree[designator] += 1
    mean = 2.0 * len(links) / len(degree) if degree else 0.0
    return len(links), mean, sum(1 for d in degree.values() if d == 0)


def hexgrid_links(out, row, patched):
    """The irregular-constellations tool's hexGrid links of the shell (naive or
    patched variant), as it built them."""
    variant = "patched" if patched else "naive"
    network = out / "networks" / ("shell_%s_%s_%s_%s.json"
                                  % (row["shell"], row["altitude_km"], row["inclination_deg"], variant))
    return {frozenset((link["source"], link["target"])) for link in json.load(open(network))["links"]}


def plus_grid_links(orbits, slots, cells, positions=None):
    """Our plusGrid, as GridTopologyImporter wires it: every satellite
    links to the satellite in the next slot of its orbit and to the one in the
    same slot of the next orbit row. With positions, links through the
    atmosphere are left out."""
    links = set()

    def add(a, b):
        if b is None or a == b:
            return
        if positions is not None and not above_atmosphere(positions[a], positions[b]):
            return
        links.add(frozenset((a, b)))

    for (orbit, slot), satellite in cells.items():
        if slots > 1:
            add(satellite, cells.get((orbit, (slot + 1) % slots)))
        if orbits > 1:
            add(satellite, cells.get(((orbit + 1) % orbits, slot)))

    return links


def has_neighbours(out, row):
    """Whether any two satellites of the shell sit in neighbouring grid
    positions, i.e. whether any ISL is possible."""
    orbits, slots, cells, _, _ = shell_grid(out, row)
    return len(plus_grid_links(orbits, slots, cells)) > 0


def write_snapshot_readme(snapshot, constellation, out, summary):
    """simulations/shells/<date>/<group>/README.md: what the snapshot holds
    for the constellation and what was generated from it."""
    date = snapshot.name
    target = SHELLS / date / constellation.group
    target.mkdir(parents=True, exist_ok=True)

    rows = read_shells(out)
    in_shells = sum(int(r["satellites_in_place"]) + int(r["satellites_misaligned"]) for r in rows)

    table = []
    epoch = ""
    without_hexgrid = False
    for row in rows:
        key = "%s_%s" % (row["altitude_km"], row["inclination_deg"])
        orbits, slots, cells, positions, epoch = shell_grid(out, row)

        stats = []
        for links in (hexgrid_links(out, row, False),
                      hexgrid_links(out, row, True),
                      plus_grid_links(orbits, slots, cells, positions)):
            count, mean, isolated = link_stats(links, cells.values())
            stats.append("%s / %.2f / %s" % (format(count, ","), mean, format(isolated, ",")))

        if (target / key / "shell.ini").is_file():
            status = "`%s`" % config_name(constellation, date, key)
            if not hexgrid_links(out, row, False):
                status += " (plusGrid only*)"
                without_hexgrid = True
        elif not plus_grid_links(orbits, slots, cells):   # the same test as --all
            status = "skipped: no ISL possible"
        else:
            status = "not generated (`--shell %s`)" % key

        table.append("| `%s` | %s | %s | %d × %d | %.0f%% | %s / %s / %s | %s / %s / %s | %s | %s | %s |" % (
            key, status, format(len(cells), ","), orbits, slots, 100.0 * len(cells) / (orbits * slots),
            row["orbits_in_place"], row["orbits_misaligned"], row["orbits_missing"],
            format(int(row["satellites_in_place"]), ","), format(int(row["satellites_misaligned"]), ","),
            format(int(row["satellites_missing"]), ","), stats[0], stats[1], stats[2]))

    epoch_iso = datetime.fromisoformat(epoch).isoformat() + "Z" if epoch else "?"
    command = "python3 code/make_shell.py snapshots/%s%s --all" % (
        date, "" if constellation.group == "starlink" else " --constellation " + constellation.group)
    lines = [
        "%s shells of snapshot %s" % (constellation.name, date),
        "===",
        "",
        "Generated by `code/make_shell.py` on %s, do not edit: re-run the generator"
        % datetime.now().strftime("%Y-%m-%d %H:%M"),
        "(`%s`). Design and background:" % command,
        "[docs/design.md](../../../../docs/design.md).",
        "",
        "## Input (`snapshots/%s/`)" % date,
        "",
        "| | |",
        "| --- | --- |",
        "| Element sets (`%s`) | %s, newest epoch %s |"
        % (constellation.elements_file, format(summary["element_sets"], ","), summary["newest_epoch"]),
        "| Catalogues (`satcat.tsv` / `satcat100k.tsv`) | updated %s / %s |" % summary["catalogues_updated"],
        "| Satellites missing from the catalogues | %s |" % format(summary["unlisted"], ","),
        "| Operational satellites | %s |" % format(summary["operational"], ","),
        "| of which in a shell | %s |" % format(in_shells, ","),
        "| of which in no shell | %s (altitude clusters of fewer than 50 satellites, or dropped by the irregular-constellations tool) |"
        % format(summary["operational"] - in_shells, ","),
        "| Synchronization epoch (`**.epoch` of every shell) | %s |" % epoch_iso,
        "",
        "## Shells",
        "",
        "| Shell | Config | Satellites | Grid (orbits × slots) | Filled | Orbits in place / misaligned / missing "
        "| Satellites in place / misaligned / missing | hexGrid | hexGrid, patched | plusGrid |",
        "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ] + table + [
        "",
        "- **Satellites** are the shell's in-place satellites, the ones simulated; misaligned",
        "  satellites have no grid position and are omitted.",
        "- The last three columns give **ISLs / mean / isolated** for each topology: the number of",
        "  links, the mean number of links per satellite, and the satellites without any.",
        "  **hexGrid** and **hexGrid, patched** are the topologies of the *All But Regular*",
        "  paper as the irregular-constellations tool builds them (3 ISLs per satellite; patched:",
        "  plus a link bridging every run of empty slots within an orbit), counted from its",
        "  output, which the simulation wires as it is.",
        "  **plusGrid** is our plusGrid, based on the +Grid of Bhattacherjee and Singla",
        "  (CoNEXT '19) (4 ISLs: both intra-orbit and both inter-orbit neighbours), derived from the grid the way `GridTopologyImporter` does, including its",
        "  atmosphere check at the epoch with a spherical Earth (the importer's log at",
        "  initialization has the exact numbers).",
        "- Every shell config has a run per topology (iteration variable `variant`);",
        "  `./run -c <config> -q runs` lists them, e.g.",
        "  `cd simulations && ./run -c %s -q runs`." % config_name(constellation, date, "<shell>"),
    ] + ([
        "- \\* **plusGrid only:** the irregular-constellations tool's hexGrid has no links for",
        "  this shell (it gives laser terminals only to Starlink buses), so its hexGrid and",
        "  hexGridPatched runs have no ISLs; run the plusGrid variant (`-r 2`).",
    ] if without_hexgrid else []) + [
        "",
    ]
    with open(target / "README.md", "w") as f:
        f.write("\n".join(lines))
    print("wrote %s" % (target / "README.md").relative_to(ROOT))


def all_shells(out):
    """The keys of every shell in which any ISL is possible."""
    keys = []
    for row in read_shells(out):
        key = "%s_%s" % (row["altitude_km"], row["inclination_deg"])
        if has_neighbours(out, row):
            keys.append(key)
        else:
            print("skipping shell %s: no two of its %s satellites are grid neighbours, no ISL is possible"
                  % (key, row["satellites_in_place"]))
    return keys


def update_shells_ini():
    """simulations/shells/shells.ini includes every generated shell."""
    includes = sorted(p.relative_to(SHELLS) for p in SHELLS.glob("*/*/*/shell.ini"))
    with open(SHELLS / "shells.ini", "w") as f:
        f.write("# Generated by code/make_shell.py, do not edit: every generated shell.\n")
        for include in includes:
            f.write("include %s\n" % include.as_posix())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("snapshot", type=Path, help="snapshot folder, e.g. snapshots/2026-09-30")
    parser.add_argument("--constellation", default="starlink", metavar="GROUP",
                        help="CelesTrak group of the constellation, its elements are <snapshot>/<GROUP>.json"
                             " (default: starlink)")
    parser.add_argument("--list", action="store_true", help="list the shells of the snapshot")
    parser.add_argument("--shell", action="append", default=[], metavar="ALT_INC",
                        help="generate this shell (repeatable), e.g. 463_53")
    parser.add_argument("--all", action="store_true",
                        help="generate every shell of the snapshot in which any ISL is possible")
    parser.add_argument("--rerun", action="store_true", help="run the irregular-constellations tool again instead of using its cached output")
    parser.add_argument("--cargo", help="path of the cargo executable (default: from PATH or ~/.cargo/bin)")
    args = parser.parse_args()

    snapshot = args.snapshot.resolve()
    if not snapshot.is_dir():
        fail("%s is not a folder" % args.snapshot)
    constellation = Constellation(args.constellation)

    elements, main_catalogue, extra_catalogue, summary = load_snapshot(snapshot, constellation)
    out = run_artifact(snapshot, constellation, main_catalogue, extra_catalogue, args.cargo, args.rerun)

    keys = list(args.shell)
    if args.all:
        keys += [key for key in all_shells(out) if key not in keys]

    if args.list or not keys:
        list_shells(out)
    for key in keys:
        make_shell(snapshot, constellation, out, key, elements)

    write_snapshot_readme(snapshot, constellation, out, summary)


if __name__ == "__main__":
    main()
