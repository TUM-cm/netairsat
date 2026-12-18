Constellation snapshots
===

Each subfolder holds one snapshot, named by the date it was downloaded
(`YYYY-MM-DD`). A snapshot consists of files downloaded by hand: one CelesTrak
JSON file per constellation, and the two GCAT catalogues, shared by all
constellations:

| File              | Source                                                                    | Used for |
| ---               | ---                                                                       | --- |
| `<group>.json`    | `https://celestrak.org/NORAD/elements/gp.php?GROUP=<group>&FORMAT=json`   | the constellation's element sets: read by the irregular-constellations tool, and converted by the generator into the TLE files flown by INET's `SatelliteMobility` |
| `satcat.tsv`      | https://planet4589.org/space/gcat/tsv/cat/satcat.tsv                      | which satellites are operational (GCAT catalogue, catalog numbers below 70000) |
| `satcat100k.tsv`  | https://planet4589.org/space/gcat/tsv/cat/satcat100k.tsv                  | the same for catalog numbers from 100000 up (all satellites launched since the US Space Force catalog passed 69999) |

`<group>` is the name of the constellation's CelesTrak group, e.g. `starlink`;
the generator takes the same name (`--constellation <group>`, default
`starlink`) and reads `<group>.json`. Check CelesTrak's list of GP groups for
the exact names of other constellations (e.g. Kuiper, Iridium NEXT, OneWeb).
The group name also makes the generated configs' prefix (`iridium-next` →
`Iridium_next_<yyyymmdd>_...`): the shipped scenarios expect `starlink.json`,
`iridium-next.json` and `qianfan.json`.

For example, from the project root:

    mkdir -p snapshots/2026-09-30 && cd snapshots/2026-09-30
    curl -o starlink.json  'https://celestrak.org/NORAD/elements/gp.php?GROUP=starlink&FORMAT=json'
    curl -o satcat.tsv     'https://planet4589.org/space/gcat/tsv/cat/satcat.tsv'
    curl -o satcat100k.tsv 'https://planet4589.org/space/gcat/tsv/cat/satcat100k.tsv'

Everything the shipped scenarios need, and how to point them at a snapshot of
another date, is in the top-level README, *Using a new snapshot*.

Notes:
- No TLE download is needed: the generator writes the TLE lines from the JSON,
  so the simulation and the irregular-constellations tool use exactly the same
  element sets. (The TLE format can't hold catalog numbers above 99999
  anyway, CelesTrak's TLE downloads leave those satellites out.) A
  `<group>.tle` downloaded together with the JSON is optional: the generator
  then cross-checks its TLE lines against it.
- CelesTrak allows a download of the same data only every two hours and blocks
  clients that fetch more often; one download per constellation and snapshot
  is all it takes.
- Download the two GCAT files together, they are updated at the same time. The
  generator reports satellites that are missing from them (launched after the
  catalogue's last update): the irregular-constellations tool treats them as
  non-operational and drops them. It only keeps satellites GCAT flags as
  operational, which GCAT does for Starlink, OneWeb, Kuiper, Iridium and
  Qianfan, among others.
- The irregular-constellations tool was written for Starlink: for other
  constellations it may find unusual shells (e.g. one shell per plane for
  OneWeb, whose planes fly at different altitudes) or stop on data it doesn't
  expect.
- The snapshot folders are not tracked in git (`.gitignore`); of this folder
  only this file and the flight tracks (below) are.

## User satellites

User satellites (satellites outside the shell that relay through it,
[docs/design.md](../docs/design.md)) fly TLEs downloaded by hand into the
snapshot, one file per satellite or several entries in one file, in
CelesTrak's three-line format (name line, lines 1 and 2). The ini reads them
directly, there is no generator step: e.g. RADARSAT-2 (NORAD 32382) for the
`UserSatRtt` configs,

    curl -o radarsat-2.txt 'https://celestrak.org/NORAD/elements/gp.php?CATNR=32382&FORMAT=tle'

Its epoch should be close to the snapshot's: SGP4 propagates the user
satellite from its TLE epoch to the shell's, so a TLE downloaded weeks later
puts it some kilometres off its real position at the simulation's start. An
older TLE of the snapshot's date comes from an archive (e.g. Space-Track's
history).

## Flight tracks

Tracked in git, next to the snapshot folders, as they belong to no snapshot.
Both are synthetic, written by `code/make_flight_track.py`: the great circle
between the airports, climb and descent over 220 km in 30 min each, cruise at
11,000 m.

| File | Flight | Written with | Used by |
| --- | --- | --- | --- |
| `jfk-fra-flight.csv` | New York JFK → Frankfurt, cruise at 900 km/h | `--from JFK --to FRA --cruise-speed 900` | `simulations/jfkfra.ini` |
| `doh-jfk-flight.csv` | Doha → New York JFK, landing at 50,400 s (the scheduled 14 h) | `--from DOH --to JFK --duration 50400` | `simulations/dohjfk.ini` |

The format is INET's `GnssTrackMobility` track (latitude, longitude,
altitude, time since takeoff; `#` comments and the header row are skipped);
the ini reads it with `readFile(absFilePath("../snapshots/<file>"))`.
