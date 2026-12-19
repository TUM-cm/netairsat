Scenarios
===

Every scenario of NetAirSat, by ini file. Each ini file explains its
scenario in detail at the top; [docs/design.md](../docs/design.md) describes
the modules they configure.

## Before you run anything

- **Build** the project and **generate the shells** from a snapshot (see the
  [README](../README.md#getting-started)). Every scenario except the probes
  needs generated shells; `fleet.ini` needs a generated fleet instead.
- **Snapshot date:** the shipped scenarios were set up with the snapshot of
  2026-09-30 and name its shells by path and config name (e.g.
  `Starlink_20260930_360_53`). With a snapshot of another date, point them at
  it first: see [Using a new snapshot](../README.md#using-a-new-snapshot).
- **Running:** from this folder, with `INET_ROOT` set to your INET
  installation:

      ./run -c <config>                         # omnetpp.ini, Qtenv
      ./run -f <file>.ini -u Cmdenv -c <config> # another ini file, Cmdenv
      ./run -f <file>.ini -c <config> -q runs   # list a config's runs

- **Runs and topologies:** every generated shell config has three runs, one
  per ISL topology: `-r 0` hexGrid, `-r 1` hexGridPatched, `-r 2` plusGrid.
  The self-standing example scenarios fix the topology and have one run per
  config.
- **Results** go to `results/`. The measurement's summary of a run,
  `results/<config>-<run>-traffic.txt`, lists what was delivered, what was
  dropped and why, one-way delays, hops and paths; the scalars and vectors are
  in the usual `.sca` / `.vec` files.

## Overview

| File | Kind | Configs |
| --- | --- | --- |
| [omnetpp.ini](#omnetppini-every-shell-with-the-base-scenario) | base scenario on every generated shell | `<Constellation>_<yyyymmdd>_<alt>_<inc>` |
| [experiments.ini](#experimentsini-routing-tests-and-comparisons) | routing tests and comparisons, included by `omnetpp.ini` | `<Test>_<shell>` |
| [islrtt.ini](#islrttini-rtt-over-the-isls) | example, self-standing | `IslRtt_Starlink_<alt>_<inc>` |
| [bentpipe.ini](#bentpipeini-bent-pipe-without-isls) | example, self-standing | `BentPipe_Starlink_<alt>_<inc>` |
| [reunion.ini](#reunionini-réunion-to-frankfurt) | example, self-standing | `ReunionRtt_Starlink_<alt>_<inc>` |
| [jfkfra.ini](#jfkfraini-new-york-to-frankfurt-flight) | example, self-standing | `JfkFra_Starlink_360_53` |
| [dohjfk.ini](#dohjfkini-doha-to-new-york-flight) | example, self-standing | `DohJfk_Starlink_<alt>_<inc>` |
| [fleet.ini](#fleetini-every-satellite-of-a-constellation) | visualization, self-standing | `Fleet_Starlink_<yyyymmdd>` |
| [probes/omnetpp.ini](#probesomnetppini-inet-probes) | checks of INET's behaviour | `P1_*` to `P9*` |

*Self-standing* files don't use `omnetpp.ini`: run them with `-f`. Each
defines its own `ShellBase`, which the generated shell configs it includes
extend, so a shell runs with that file's scenario instead of the base one.

The example scenarios on "every Starlink shell" have one config per Starlink
shell of 2026-09-30: `356_43`, `360_53`, `463_53`, `466_97`, `471_53`,
`483_43` and `572_70`.

## omnetpp.ini: every shell with the base scenario

`ShellBase` and the include of every generated shell
(`shells/shells.ini`): each generated config
`<Constellation>_<yyyymmdd>_<alt>_<inc>` (e.g. `Starlink_20260930_483_43`)
runs that shell with:

- **Ground stations:** Lima, Los Angeles, Munich, Warsaw, Sydney, Tokyo,
  Frankfurt and Washington.
- **Aircraft:** four flights with tracks in the ini: JFK – LHR, LAX – HND
  (across the antimeridian), DXB – GRU and LHR – BUD.
- **Traffic:** pings every second Lima → Tokyo, Munich → Sydney and Munich →
  Frankfurt; UDP Lima → Tokyo (10 × 1,000 B per second).
- **Network:** the three ISL topologies as runs, the `AddressPlan`, the
  central routing on shortest-delay paths (recomputed on every link change
  and every second), dual stack IPv4 / IPv6, the measurement.
- 24 h of simulated time.

## experiments.ini: routing tests and comparisons

Included by `omnetpp.ini`. Each test is a config that is not runnable alone;
it is combined with a generated shell config, the test first, e.g.
`[Config Sites_Qianfan]` with `extends = Sites, Qianfan_20260930_1068_89`.
The file ends with the combinations for the 2026-09-30 shells; for another
snapshot, add your own. Every test makes the self-checks of the addressing,
the routing and the link state fatal.

| Test | What it does | Length | Combined with |
| --- | --- | --- | --- |
| `HandoverTest` | dense UDP towards Frankfurt from a station with one GSL (Warsaw) and one with five (Munich): what handovers lose | 2 h | Iridium NEXT |
| `ScaleTest` | a UDP mesh between all terminals, for wall-clock time and memory | 10 min | Starlink 483_43 and 356_43, Qianfan |
| `Sites` | plain INET hosts behind Munich and Frankfurt (`SiteNetwork.ned`, `sites.xml`): UDP, TCP and pings across the constellation | 1 h | Qianfan, Iridium NEXT |
| `RouterTest` | the mesh of `ScaleTest` with Warsaw and Washington in mode `"router"`, relaying between their GSLs | 10 min | Qianfan, Iridium NEXT |
| `Ipv6Test` | the traffic of `ShellBase` again over IPv6, side by side with IPv4, plus TCP and pings from an aircraft | 24 h | Iridium NEXT, Qianfan, Starlink 360_53 |
| `SourceRoutingTest` | `Ipv6Test` with every IPv6 datagram source-routed (`SourceRouting`) | 24 h | Iridium NEXT, Qianfan, Starlink 360_53 |
| `DraTest` | `Ipv6Test` with every IPv6 datagram routed hop by hop on the grid (`DraRouting`, after [DRA](../docs/design.md#per-packet-routing-the-forwarding-framework)) | 24 h | Iridium NEXT, Qianfan, Starlink 360_53 |
| `SiteTunnelTest` | `Sites` with the sites' IPv4 carried in IPv6 and source-routed | 1 h | Qianfan |
| `CompareRouting` | five endpoint pairs pinged every 100 ms; shortest delay, min hop, source routing and DRA-like, each with routes recomputed every 100 ms, every 1 s or on link changes only (36 runs) | 30 min | Starlink 360_53 |
| `CompareRelays` | the same pairs with every station in mode `"endpoint"` or `"router"` (6 runs) | 30 min | Starlink 360_53 |
| `FlightRtt` | RTT from the JFK – LHR flight to Washington and Frankfurt | 7.1 h | Qianfan, Iridium NEXT, Starlink 360_53 |
| `StationRtt` | RTT between Munich, Los Angeles and Sydney | 24 h | Qianfan, Iridium NEXT, Starlink 360_53 |
| `UserSatRtt` | RTT from the user satellite RADARSAT-2, relayed by the shell, to Munich (its TLE downloaded into the snapshot, see [snapshots/README.md](../snapshots/README.md)) | 24 h | Iridium NEXT, Qianfan, Starlink 360_53 and 466_97 |

Runnable configs are named `<Test>_<shell>`, e.g. `Sites_Qianfan`,
`SourceRoutingTest_Starlink_360_53`; select the topology with `-r` as for
every shell. On Iridium NEXT only the plusGrid (`-r 2`) has ISLs.

## The example scenarios

Self-standing, each on its own network setup: the plusGrid (except the bent
pipe), the central routing on shortest-delay paths, IPv4 only, and only the
terminals named below. Ground stations link to the highest satellites above
10°, aircraft above 20°, each link held 15 s. A ping without an answer
leaves a gap in the RTT vector: no route, or a reply lost at a handover.

### islrtt.ini: RTT over the ISLs

Four pairs of ground stations ping once a second: Munich → Frankfurt
(~300 km), Munich → New York (~6,500 km), Munich → Sydney (~16,300 km) and
Harare → Frankfurt (~7,400 km). Munich and Harare have one GSL each (user
terminals), the others five (gateways). 24 h, on every Starlink shell.

### bentpipe.ini: bent pipe without ISLs

Munich pings Frankfurt and sends UDP to it with **no ISLs**: the only path is
station – satellite – station, over a satellite both stations see at the
same time. Each station keeps up to five GSLs. The routing's
`unreachablePairs` vector records the bent pipe's outages. 24 h, on every
Starlink shell.

### reunion.ini: Réunion to Frankfurt

Réunion (one GSL) pings Frankfurt (five GSLs) every second, ~9,200 km over
the ISLs. The route mirrors a RIPE Atlas Starlink probe in Réunion measured
by Mohan et al.; the scenario itself is synthetic (the reference is in the
file). 24 h, on every Starlink shell.

### jfkfra.ini: New York to Frankfurt flight

An aircraft flies JFK → FRA (`../snapshots/jfk-fra-flight.csv`, a synthetic
great-circle track, 7.4 h) and pings Washington DC and Frankfurt once a
second. One run, on Starlink 360_53.

### dohjfk.ini: Doha to New York flight

An aircraft flies DOH → JFK (`../snapshots/doh-jfk-flight.csv`, a synthetic
great-circle track, 14 h) and pings nine ground stations once a second:
Doha, Sofia, Milan, Warsaw, Frankfurt, Madrid, London, New York and Montreal.
A synthetic scenario inspired by the in-flight measurements of Zhao and Pan
(the reference is in the file), whose route and station places it follows
without using their data. On every Starlink shell.

The flight tracks are written by `../code/make_flight_track.py`; see
[snapshots/README.md](../snapshots/README.md) for how, and for tracks of other
routes.

## fleet.ini: every satellite of a constellation

Every satellite of a constellation's snapshot flying, not only those in a
shell: for Starlink on 2026-09-30, 11,127 satellites. No ISLs, no terminals,
no routing, no traffic; a picture of the whole constellation on the world
map, with recording and most visualization off so that Qtenv stays usable.
Generate the fleet first:

    python3 code/make_fleet.py snapshots/2026-09-30   # from the project root

24 h; config `Fleet_Starlink_20260930`.

## probes/omnetpp.ini: INET probes

Small hand-made networks that check how INET 4.7 behaves where the design
depends on it (disabled channels, GSLs reconnected under load, IPv6 routes
after a handover, netfilter hooks, routing headers, sites). They need no
snapshot. Run them all with `probes/runall`; see
[probes/README.md](probes/README.md).

## Other files

- `ConstellationNetwork.ned`: the network of every scenario except the
  probes.
- `SiteNetwork.ned`, `sites.xml`: `ConstellationNetwork` with sites behind
  Munich and Frankfurt, and its configurator XML (`Sites`, `SiteTunnelTest`).
- `run`: starts the simulation from the command line.
