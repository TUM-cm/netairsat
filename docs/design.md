NetAirSat design
===

This document describes how NetAirSat is built and why: the constellation
shells, the terminals and their links, the routing, and the INET behaviour the
design depends on. The [README](../README.md) covers installation, the
scenarios and how to run them.

The design follows two principles throughout:

- **Plain INET.** Satellites, ground stations, aircraft and user satellites
  are INET routers; every node forwards with INET's own `Ipv4` and `Ipv6`.
  NetAirSat adds modules next to INET, and changes nothing in INET. Any INET
  network can be attached behind a ground station unchanged.
- **Mechanism and decision are separate.** Wherever there is a choice (which
  satellite a terminal links to, which routes are installed, how a packet is
  forwarded), a mechanism module carries the choice out and a replaceable
  decision module, selected by `typename` in the ini, makes it: the
  separation of policy and mechanism [[hydra]].

## Contents

- [Constellation shells](#constellation-shells)
- [Terminals and ground-satellite links](#terminals-and-ground-satellite-links)
- [Routing](#routing)
- [Measurement](#measurement)
- [Coexistence with INET](#coexistence-with-inet)
- [INET behaviour the design relies on](#inet-behaviour-the-design-relies-on)
- [Related simulators](#related-simulators)
- [Limitations](#limitations)
- [References](#references)

## Constellation shells

A *shell* is one altitude and inclination of a real constellation (e.g.
Starlink's 53° shell at 360 km). NetAirSat simulates the satellites of a shell
as they were on the day of a *snapshot*: orbital data downloaded by the user.

### Where each part comes from

| What | Where it comes from |
| --- | --- |
| which satellites form the shell | the [irregular-constellations tool][ic-tool], offline, once per snapshot |
| each satellite's grid position (orbit, slot) | the irregular-constellations tool, offline |
| the shell's TLE file | `code/make_shell.py`, converted from the same CelesTrak JSON that the irregular-constellations tool reads |
| satellite positions and velocities over time | INET's `SatelliteMobility` (SGP4 [[sgp4]]), from the shell's TLE entries |
| which pairs get an ISL: hexGrid (naive or patched) | the irregular-constellations tool's output, wired as it is |
| which pairs get an ISL: plusGrid | `GridTopologyImporter`, from the grid positions |
| link lengths, delays, enabling and disabling | `TopologyBuilderBase`, from INET's positions, during the run |

The irregular-constellations tool reconstructs the grids of real shells for
the paper [*All But Regular: Revisiting the Starlink
Constellation*][abr-paper]. It is a git submodule under
`vendor/irregular-constellations` and is run unmodified, as a separate
program; NetAirSat only reads the files it writes. Its code is not linked,
copied or translated into NetAirSat, and the hexGrid is taken from its output
as data rather than re-derived, so the topology is the paper's by
construction.

### Inputs: snapshots

A snapshot is a folder `snapshots/<date>/` with files downloaded by hand (see
[snapshots/README.md](../snapshots/README.md)): one CelesTrak JSON file per
constellation (`<group>.json`) and the two GCAT catalogues (`satcat.tsv`,
`satcat100k.tsv`). There are no automated downloads: a snapshot stays
reproducible, and CelesTrak allows the same download only every two hours.
The GCAT catalogues are required because the irregular-constellations tool
keeps only satellites listed as operational, which removes failed satellites
still at shell altitude. Snapshots are not part of the repository.

### The generator: `code/make_shell.py`

1. **Checks the inputs** and stops with a clear message if a file is missing
   or malformed; reports satellites of the JSON missing from the catalogues.
2. **Runs the irregular-constellations tool** on the snapshot: it puts the
   snapshot's files in place of the submodule's input files, runs it, and
   restores the originals so the submodule stays clean. The output is cached
   in the snapshot folder.
3. **Reads the shell's graph:** its satellites (international designator,
   orbit, slot), the grid dimensions, and the hexGrid links of the naive and
   the patched variant.
4. **Converts each satellite's element set to TLE.** The TLE file is
   generated, not downloaded, so the irregular-constellations tool and INET
   see identical element sets from one download, and because CelesTrak's TLE
   download leaves out every satellite with a catalog number above 99999.
   Those are written in Alpha-5 (`A0001` = 100001), which INET's SGP4
   supports. The conversion follows CelesTrak's own formatting (checked
   against its TLE download of the same element sets: identical except for
   rare differences in the last digit of BSTAR).
5. **Writes** `simulations/shells/<date>/<group>/<alt>_<inc>/`: `sats.tle`
   (ordered by orbit and slot, so `sat[i]` flies entry *i*), `grid.json`
   (per satellite its index, designator, orbit and slot, plus the hexGrid
   links) and `shell.ini` (a config extending `ShellBase`), and adds the
   shell to `simulations/shells/shells.ini`, which `omnetpp.ini` includes.

Satellites without a grid position (misaligned) are omitted. The generated
shells are not tracked in git: everyone generates them from their own
snapshot.

### The ISL topologies: `GridTopologyImporter`

The satellites are a static `sat[]` vector created by NED, so INET's
configurators, routing and visualizers find them at initialization like any
other node. The importer wires the ISLs onto the satellites' PPP interfaces
(`pppg[0..3]`) while the network is built, before initialization, so PPP and
INET's configurators find them in place like NED connections. Three
topologies per shell, the runs of each shell config (iteration variable
`variant`):

- **`hexGrid`** and **`hexGridPatched`:** the topologies of the *All But
  Regular* paper, as the irregular-constellations tool built them (3 ISLs per
  satellite; the patched variant adds a link bridging every run of empty
  slots within an orbit). Satellites the irregular-constellations tool gives
  no laser terminals (the first generation) have no links.
- **`plusGrid`:** our plusGrid, based on the +Grid of Bhattacherjee and
  Singla [[plus-grid]]: each satellite links to its two neighbours within its
  orbit and its two neighbours in the adjacent orbits, derived from the grid
  positions. There are no links across holes (empty slots or missing orbits)
  or beyond a satellite's `islTerminals`. First-generation satellites take
  part.

During the run, `TopologyBuilderBase` updates every link's delay from the
satellites' positions and disables links that are too long or whose straight
line passes through the atmosphere (`atmosphereAltitude`, default 100 km);
a disabled link's PPP interfaces lose their carrier on both ends. At t = 0
the lengths of the links shared with the hexGrid are checked against the
lengths the irregular-constellations tool computed, which checks that INET's
SGP4 and the irregular-constellations tool's propagation agree. The ISL graph is dumped as JSON.

## Terminals and ground-satellite links

### Terminals

A *terminal* is a node outside the shell that links to the shell's
satellites. All terminals extend `SatelliteTerminal` (a `GslRouter`: an INET
`Router` with ground-satellite link interfaces) and differ only in their
mobility:

| Terminal | Module | Mobility |
| --- | --- | --- |
| ground station (`gs[]`) | `GroundStation` | INET's `StationaryMobility` (latitude, longitude, altitude in the ini) |
| aircraft (`plane[]`) | `Aircraft` | INET's `GnssTrackMobility`: great-circle interpolation between waypoints, from a CSV track (`code/make_flight_track.py` writes synthetic ones) |
| user satellite (`usersat[]`) | `UserSatellite` | INET's `SatelliteMobility`, from a TLE downloaded into the snapshot |

A terminal is a router with its own prefixes: the network behind it (a site,
an aircraft's cabin, a satellite's payload).

### Ground-satellite links (GSLs)

GSLs are PPP links created at runtime. Every satellite has one GSL gate per
terminal (`gslg[terminalIndex]`; ground stations first, then aircraft, then
user satellites), so a terminal's link always ends on the same gate of
whichever satellite it uses, and any number of terminals can share a
satellite. Each terminal has `numGroundLinks` GSL interfaces, and can be
linked to several satellites at once.

GSLs are only connected at runtime, never during initialization: at runtime
OMNeT++ sets a channel up while connecting it, which PPP needs as soon as it
is connected.

Per terminal, a `GroundLink` compound holds the mechanism and the decision:

- **`GroundLinkController`** (mechanism): lists the *candidates*, the
  satellites visible from the terminal with elevation, azimuth and range;
  asks the policy at its decision points (t = 0, the time the policy asked
  for, and when a link's satellite is no longer visible); connects and
  disconnects the links (delay = distance / c, updated every
  `updateInterval`); records link changes, durations, the elevation and range
  when linking, the number of active links and the delay of the shortest
  one. A link that keeps its satellite is never touched, so a handover on
  one link does not interrupt the others.
- **The policy** (`IGroundLinkPolicy`, decision): given the candidates and
  the state of every link, it assigns a satellite (or none) to the link that
  is due, and returns the time of the link's next decision. Static and
  dynamic hold times fit the same interface. The policies in place,
  `MaxElevationPolicy` (default) and `NearestSatellitePolicy`, are both
  `StaticHoldPolicy`s: with *K* links, each link keeps its satellite while
  that satellite stays among the *K* best ranked, otherwise it takes the best
  ranked satellite no other link uses; a link is re-decided every `holdTime`.
  The default hold time is 15 s, the interval at which Starlink reassigns
  user terminals to satellites [[starlink-15s]].

**Visibility.** For ground stations and aircraft, a satellite is a candidate
above an elevation mask (`minElevation`; the default, 25°, is Starlink's
minimum elevation as Hypatia uses it [[hypatia]]; the scenarios set their
own). The elevation is measured against the local horizon at the terminal's
current position, so a moving aircraft gets correct values; its roll and pitch
are ignored. A user satellite can look up, down or sideways, so for it the
mask is off and two other limits apply instead: the range of its terminal
(`maxRange`, 5,000 km by default) and a line of sight clear of the Earth and
its atmosphere (the same test as for the ISLs, `src/Common/LineOfSight.h`).
Its default policy is `NearestSatellitePolicy`, the shortest range being the
shortest delay; with one link it is Hypatia's mode in which a ground station
connects to its nearest satellite [[hypatia]].

**`GslPpp`.** INET's `Ppp` cancels a transmission cut by a disconnect but
keeps the frame; after the next connect it believes it is still sending and
never sends again. Since a GSL is disconnected and reconnected at every
handover, the GSL interfaces (`GslPppInterface`) use `GslPpp`, a subclass of
`Ppp` that also releases the frame. The ISLs, which are disabled rather than
disconnected, and the sites keep INET's PPP.

## Routing

### Goals

Packets from any terminal, or from the network behind it, reach any other
terminal's network over the ISLs and GSLs, **reliably**: no packet is lost
because of the routing while links come and go, and every loss that routing
cannot avoid (a single-link terminal switching satellite, a full queue) is
counted with its reason. Routing protocols are interchangeable modules, and
two families fit side by side, under identical link events:

- **table-based:** routes computed from the topology and written into every
  node's IPv4 and IPv6 routing tables;
- **per-packet:** the ingress terminal puts routing information into the
  packet, and every satellite decides the next hop on its own, from that
  information and what it knows locally.

### Architecture

Four layers, each a set of replaceable modules behind interfaces:

```
  measurement    Measurement: every datagram followed end to end         (protocol-agnostic)
  ─────────────────────────────────────────────────────────────────────────────────────────
  data plane     INET Ipv4 / Ipv6 + routing tables   ForwardingHook + IForwardingProtocol
                 (every node, stock INET)            + IHeaderCarrier   (per node, optional)
  ─────────────────────────────────────────────────────────────────────────────────────────
  control plane  CentralRoutingController (IRoutingPolicy, IRouteInstaller),
                 or OnDemandRouting (paths on request, installs nothing)
  ─────────────────────────────────────────────────────────────────────────────────────────
  link state     LinkStateService: global view and per-node neighbour views,
                 fed by ILinkStateProviders: TopologyBuilderBase (ISLs), GroundLinkController (GSLs)
```

What a module may know is part of its interface, so a local protocol can't
use global knowledge by accident:

- the **global view** (`IGlobalLinkView`): every node and link, with
  positions, for the central control plane and for decisions that are global
  by design (a source route chosen at the ingress);
- the **neighbour view** (`INeighbourView`, per node): the node's own
  position, its current neighbours and links, and the occupancy of its own
  output queues; the only view a satellite's forwarding protocol gets. Its
  implementation, `OracleNeighbourView`, is exact and instantaneous.

### Terminal roles

Terminals reach each other only over the constellation; there are no
terrestrial links between ground stations. Each terminal has a `mode`:

- `"endpoint"` (default): it sends and receives traffic for its own prefixes
  only, and is never a hop between two satellites;
- `"router"`: it also relays other terminals' traffic between its GSLs, so a
  path may go satellite – terminal – satellite (ground relays
  [[ground-relays]], [[no-isl]]).

Satellites only forward; they own no prefixes.

### Link state

`ILinkStateProvider`s report their links and changes: `TopologyBuilderBase`
the ISLs (enabled or not, length), every `GroundLinkController` its GSLs.
`LinkStateService` collects them into the views above and emits one
`linkStateChanged` signal per simulation time after any change, so every
consumer sees the same, batched state. A new kind of link is a new provider,
with no changes to the protocols.

### Addressing: `AddressPlan`

Assigned at initialization, independent of the control plane in use:

- every terminal owns fixed prefixes (`prefixes`, default a /24 of
  `100.64.0.0/10`, the shared address space [[rfc6598]], per terminal;
  `prefixes6`, default a /48 of `fd00::/32`, unique local addresses
  [[rfc4193]], though with a Global ID of zero instead of a random one),
  independent of the satellite it is linked to, so addresses don't change at
  handovers;
- every satellite gets a router address of `satelliteAddressBase`
  (`10.255.0.0/16`; IPv6: `fd00:ffff::/96`);
- every ISL gets a /30 of `islAddressBase` (`10.0.0.0/16`; like the
  satellites' addresses, private addresses [[rfc1918]]) in one pass. The
  network configurator assigns no addresses in the shells, since its search
  for free subnets takes hours on the largest shells; IPv6 ISLs use
  link-local addresses;
- GSL interfaces borrow router addresses, like unnumbered point-to-point
  links [[rfc1812]]: a terminal's its own, a satellite's one of its own.
  They need an address, because INET's `Ipv4` delivers a packet that arrives
  on an interface without an address to the node itself instead of
  forwarding it;
- the network behind a terminal is addressed from its prefixes by INET's
  configurator, as usual.

`AddressPlan` also answers which terminal owns an address, for the forwarding
and the measurement.

### Table-based routing: `CentralRoutingController`

The central control plane follows Hypatia [[hypatia]], computed inside the
simulation from the live state, since the GSLs are chosen at runtime by the
policies:

- it recomputes on every `linkStateChanged` and every `recomputeInterval`
  (default 1 s; 0: on link changes only);
- it builds a `RoutingGraph` (satellites and terminals, edges with their
  outgoing interface, length, datarate and kind) and asks the policy
  (`IRoutingPolicy`) for the next hop of every node towards every
  destination terminal. `ShortestDelayPolicy` (default) runs Dijkstra's
  algorithm [[dijkstra]] once per destination on length / c, as
  delay-shortest routing over the ISL graph does [[handley-delay]],
  [[hypatia]]; `MinHopPolicy` counts hops, ties broken
  by delay. A path starts and ends at a terminal; only terminals in mode
  `"router"` appear inside one;
- it installs the result through one `IRouteInstaller` per address family,
  diffing against the routing table's actual content: only changed routes
  are touched, and routes it did not create never are;
- after every installation it walks the next hops from every node to every
  destination, and stops with the path in the message on a loop or a
  blackhole.

Destinations are the terminals' prefixes, not the satellites: a few routes
per terminal on each node, instead of all pairs of nodes. Routes point at an
outgoing interface without a next-hop address (IPv4: every link is
point-to-point; IPv6: the neighbour's link-local address). INET's default
TTL and hop limit are far too small for long ISL paths (shortest-delay paths
on the largest Starlink shells reach more than 80 hops), so both are raised
to 255 (`Ipv6HopLimit` for IPv6).

`OnDemandRouting` is a control plane that installs nothing: its path service
computes one Dijkstra per destination asked for, cached until the link state
changes, for source routing at the ingress and for the measurement's intended
paths.

### Per-packet routing: the forwarding framework

Every node can have a `forwarder` (`Forwarding`, off by default), configured
for all nodes at once:

- **`ForwardingHook`** (mechanism): registers with the node's `Ipv6` as a
  netfilter hook (prerouting and local-out), as INET's own GPSR does; finds
  each packet's *stage* at this node (ingress: a terminal, packet from its
  site or itself; transit: a satellite, or a terminal in mode `"router"`;
  egress: a terminal, packet for its own prefix); asks the protocol; and
  carries out its decision: send on a given interface (bypassing the routing
  table), deliver, hand back to the routing table, or drop with a reason;
- **the protocol** (`IForwardingProtocol`, decisions): one module for all
  stages, which sees only its context, its neighbour view and the packet's
  header;
- **the carrier** (`IHeaderCarrier`): where the protocol's header goes; by
  default `Ipv6RoutingHeaderCarrier`, an IPv6 routing extension header
  [[rfc8200]] of a routing type of our own (253 for `SourceRouting`, 254 for
  `DraRouting`, the two for experiments [[rfc4727]]), the natural place for
  segment routing [[srh]]. The ingress adds it, the egress removes it. Unlike
  RFC 8200's routing header, which only the node named in the destination
  address processes (segment routing moves the next segment there), ours is
  read at every node on the way, the destination address stays the
  destination terminal's, and the segments-left field holds what the
  protocol puts there (`DraRouting`: its retargets). INET's `Ipv6` forwards
  such a packet without looking at the header (probe P9).

Packets that carry a routing header are IPv6. IPv4 follows the routing
tables, except a site's IPv4 traffic with `encapsulateIpv4`: the terminals
tunnel it in IPv6 [[rfc2473]] across the constellation, so a per-packet
protocol routes it
too, and the sites see plain IPv4 at both ends. A packet without a header
(e.g. an ICMPv6 error a satellite originates) goes by the routing table, so
per-packet protocols can be partial and coexist with the tables.

Protocols in place:

- **`SourceRouting`:** topological source routing. The ingress lists every
  node of the path (from the central controller or `OnDemandRouting`, as a
  path computation element [[pce]] would give it), each
  node sends the packet to the next one in the list over its link to that
  neighbour. A packet keeps its path even when the routes change while it is
  in flight; a link of the path gone by then is a drop with a reason or a
  fallback to the routing tables (`onBrokenPath`).
- **`DraRouting`:** a protocol in the manner of DRA [[dra]], deciding hop by
  hop on the shell's grid. The ingress picks the destination terminal's
  satellite closest in the grid (its location taken from the global view, as
  DRA assumes it known); each satellite delivers over a GSL to the
  destination if it has one, otherwise forwards to a neighbour strictly
  closer to that satellite in the grid (orbits and slots, each the shorter
  way around). If the destination's satellite changed in flight, the packet
  is retargeted; with no neighbour closer (a hole in the grid), it falls back
  to the routing tables.

## Measurement

`Measurement` follows every datagram between terminals, whatever the
protocol, from INET's signals and simulation-only packet tags (nothing
measured changes packet sizes):

- delivered: one-way delay, hops, the links it crossed, and whether it took
  the path the routing intended;
- dropped: the reason (no route, TTL expired, queue overflow, interface down,
  a protocol's own reason) and the node;
- lost at a handover: frames still on a GSL when it was disconnected, which
  INET doesn't report;
- in flight at the end of the run.

Delivered + dropped + lost at a handover + in flight = sent: nothing is lost
without a trace. The summary per run is `results/<config>-<run>-traffic.txt`.

## Coexistence with INET

An INET network attached behind a ground station sees the constellation as an
ordinary dual-stack router. The station is its default gateway; it never sees
constellation routes or routing headers. Its addresses and routes come from
INET's configurator (addresses from the station's prefix,
`<autoroute sourceHosts="..."/>` limited to the site's nodes, so the
configurator doesn't fill the satellites' tables). Applications need nothing
special. No NetAirSat module touches routes it did not create, so routing
protocols inside a site can run as usual.

What is not stock INET: the GSLs are connected at runtime by
`GroundLinkController`, so INET's configurator does not know them; the GSL
interfaces use `GslPpp`; and the routing header's routing type is
NetAirSat's own, so packets carrying it never leave the constellation.

## INET behaviour the design relies on

The probes in `simulations/probes/` (see its
[README](../simulations/probes/README.md)) check, on small hand-made
networks, how INET 4.7 behaves where the design depends on it:

| Question | INET 4.7 | Consequence |
| --- | --- | --- |
| A channel disabled at runtime | both ends lose their carrier; `Ipv4` stops using the routes over it and drops with a reason | disabled ISLs need no extra handling |
| A GSL disconnected under load and reconnected elsewhere | `Ppp` stops sending for good; packets arriving on an interface without an address go to the node itself | `GslPpp`; GSL interfaces borrow router addresses |
| GSL interfaces at initialization | the default configurator gives every unconnected GSL interface a subnet of its own | `AddressPlan` addresses the GSLs, not the configurator |
| The PPP queue | `DropTailQueue` of 10,000 packets, no byte limit | an explicit capacity in `ShellBase` |
| IPv6 routes over an interface that loses its carrier | `Ipv6RoutingTable` deletes them and never restores them (`Ipv4RoutingTable` keeps them) | the IPv6 route installer reinstalls them whenever the link returns |
| Netfilter hooks | an interface request from the prerouting hook overrides the routing table; not from the IPv6 forward hook | the forwarding hook uses prerouting and local-out |
| An IPv6 routing header of our own type | inserted, updated in transit and removed without loss; transit nodes ignore it | `Ipv6RoutingHeaderCarrier` |
| A site behind a station | addressed from the station's prefix; `<autoroute sourceHosts>` keeps routes out of the satellites | how the sites are configured |

## Related simulators

Hypatia [[hypatia]] simulates LEO constellations at packet level in ns-3,
StarPerf [[starperf]] characterizes the network performance of
mega-constellations, StarryNet [[starrynet]] lets researchers evaluate
integrated space and terrestrial networks in emulation, and Celestial
[[celestial]] emulates a constellation to test software at the LEO edge. On
OMNeT++, the CNI Open Source Satellite Simulator [[os3]] is an earlier
satellite simulator, and FLoRaSat [[florasat]] simulates LoRa-based
direct-to-satellite IoT networks, in its second version with cross-linked LEO
constellations [[florasat2]]. NetAirSat stays inside OMNeT++ and INET: every
node is an INET router with INET's own IPv4 and IPv6, the shells come from
measured snapshots with their irregular grids, the terminals (ground stations,
aircraft and user satellites) choose their satellites at runtime, and any INET
network can be attached behind a ground station.

## Limitations

- **Scale of the terminals:** every satellite has a GSL interface per
  terminal, so the number of interfaces grows with satellites × terminals.
  A few dozen terminals are fine; thousands (realistic air traffic, a fleet
  of user satellites) are not practical.
- **One epoch per snapshot:** the grid positions are fixed at the snapshot's
  epoch; the real constellation drifts away from that grid over days, so
  long runs no longer reflect it.
- **One shell per simulation:** no links between shells.
- **No terrestrial links** between ground stations.
- **Links:** GSLs and ISLs are PPP links with a delay and a datarate, no
  radio model; an aircraft's elevation mask ignores its attitude.
- **No ECMP through the routing tables:** INET forwards over the first of
  several equal routes.
- **Catalog numbers:** Alpha-5 ends at 339999; beyond it the TLE format
  can't identify satellites.

## References

- P. Ronchetti, S. Das, L. Vanbever, S. Vissicchio. [*All But Regular:
  Revisiting the Starlink Constellation*][abr-paper]. LEO-NET '26, ACM.
  The [irregular-constellations tool][ic-tool]; to cite it, see its
  [CITATION.cff][ic-cff].
- D. Bhattacherjee, A. Singla. [*Network Topology
  Design at 27,000 km/hour*][plus-grid]. CoNEXT '19, ACM.
- D. A. Vallado, P. Crawford, R. Hujsak, T. S. Kelso.
  [*Revisiting Spacetrack Report #3*][sgp4]. AIAA/AAS Astrodynamics
  Specialist Conference, 2006 (AIAA 2006-6753).
- N. Mohan, A. E. Ferguson, H. Cech, R. Bose,
  P. R. Renatin, M. K. Marina, J. Ott. [*A Multifaceted Look at Starlink
  Performance*][starlink-15s]. WWW '24, ACM.
- M. Handley. [*Delay is Not an Option: Low
  Latency Routing in Space*][handley-delay]. HotNets '18, ACM.
- S. Kassing, D. Bhattacherjee, A. B. Águas,
  J. E. Saethre, A. Singla. [*Exploring the "Internet from space" with
  Hypatia*][hypatia]. IMC '20, ACM.
- M. Handley. [*Using Ground Relays for Low-Latency
  Wide-Area Routing in Megaconstellations*][ground-relays]. HotNets '19, ACM.
- Y. Hauri, D. Bhattacherjee, M. Grossmann, A. Singla.
  [*"Internet from Space" without Inter-satellite Links*][no-isl].
  HotNets '20, ACM.
- E. Ekici, I. F. Akyildiz, M. D. Bender. [*A Distributed
  Routing Algorithm for Datagram Traffic in LEO Satellite Networks*][dra].
  IEEE/ACM Transactions on Networking 9(2), 2001.
- C. Filsfils, D. Dukes, S. Previdi, J. Leddy,
  S. Matsushima, D. Voyer. [*IPv6 Segment Routing Header (SRH)*][srh].
  RFC 8754, 2020.
- E. W. Dijkstra. [*A Note on Two Problems in Connexion with
  Graphs*][dijkstra]. Numerische Mathematik 1, 1959.
- A. Farrel, J.-P. Vasseur, J. Ash. [*A Path Computation Element
  (PCE)-Based Architecture*][pce]. RFC 4655, 2006.
- B. Fenner. [*Experimental Values in IPv4, IPv6, ICMPv4, ICMPv6, UDP, and
  TCP Headers*][rfc4727]. RFC 4727, 2006.
- A. Conta, S. Deering. [*Generic Packet Tunneling in IPv6
  Specification*][rfc2473]. RFC 2473, 1998.
- Z. Lai, H. Li, J. Li. [*StarPerf: Characterizing Network Performance for
  Emerging Mega-Constellations*][starperf]. ICNP 2020, IEEE.
- T. Pfandzelter, D. Bermbach. [*Celestial: Virtual Software System Testbeds
  for the LEO Edge*][celestial]. Middleware '22, ACM.
- S. Niehoefer, S. Subik, C. Wietfeld. [*The CNI Open Source Satellite
  Simulator based on OMNeT++*][os3]. SIMUTools 2013, ICST.
- Z. Lai et al. [*StarryNet: Empowering Researchers to Evaluate Futuristic
  Integrated Space and Terrestrial Networks*][starrynet]. NSDI '23, USENIX.
- J. A. Fraire, P. Madoery, M. Ait Mesbah, O. Iova, F. Valois. [*Simulating
  LoRa-Based Direct-to-Satellite IoT Networks with FLoRaSat*][florasat].
  WoWMoM 2022, IEEE.
- A. Y. Choquenaira-Florez, R. Ohs, J. A. Fraire, H. Rivano. [*FLoRaSat 2:
  Simulating Cross-Linked Direct-to-Satellite IoT LEO
  Constellations*][florasat2]. ASMS/SPSC 2025, IEEE.
- S. Deering, R. Hinden. [*Internet Protocol, Version 6 (IPv6)
  Specification*][rfc8200]. RFC 8200, 2017.
- J. Weil, V. Kuarsingh, C. Donley, C. Liljenstolpe, M. Azinger.
  [*IANA-Reserved IPv4 Prefix for Shared Address Space*][rfc6598]. RFC 6598,
  2012.
- Y. Rekhter, B. Moskowitz, D. Karrenberg, G. J. de Groot, E. Lear.
  [*Address Allocation for Private Internets*][rfc1918]. RFC 1918, 1996.
- R. Hinden, B. Haberman. [*Unique Local IPv6 Unicast Addresses*][rfc4193].
  RFC 4193, 2005.
- F. Baker (ed.). [*Requirements for IP Version 4 Routers*][rfc1812].
  RFC 1812, 1995.
- R. Levin, E. Cohen, W. Corwin, F. Pollack, W. Wulf. [*Policy/Mechanism
  Separation in Hydra*][hydra]. SOSP '75, ACM.

[ic-tool]: https://github.com/nsg-ethz/irregular-constellations
[ic-cff]: https://github.com/nsg-ethz/irregular-constellations/blob/main/CITATION.cff
[abr-paper]: https://doi.org/10.1145/3789240.3827597
[plus-grid]: https://doi.org/10.1145/3359989.3365407
[sgp4]: https://doi.org/10.2514/6.2006-6753
[starlink-15s]: https://doi.org/10.1145/3589334.3645328
[handley-delay]: https://doi.org/10.1145/3286062.3286075
[hypatia]: https://doi.org/10.1145/3419394.3423635
[ground-relays]: https://doi.org/10.1145/3365609.3365859
[no-isl]: https://doi.org/10.1145/3422604.3425938
[dra]: https://doi.org/10.1109/90.917071
[srh]: https://doi.org/10.17487/RFC8754
[dijkstra]: https://doi.org/10.1007/BF01386390
[pce]: https://doi.org/10.17487/RFC4655
[rfc4727]: https://doi.org/10.17487/RFC4727
[rfc2473]: https://doi.org/10.17487/RFC2473
[starperf]: https://doi.org/10.1109/ICNP49622.2020.9259357
[celestial]: https://doi.org/10.1145/3528535.3531517
[os3]: https://doi.org/10.4108/icst.simutools.2013.251580
[starrynet]: https://www.usenix.org/conference/nsdi23/presentation/lai-zeqi
[florasat]: https://doi.org/10.1109/WoWMoM54355.2022.00072
[florasat2]: https://doi.org/10.1109/ASMS/SPSC64465.2025.10946025
[rfc8200]: https://doi.org/10.17487/RFC8200
[rfc6598]: https://doi.org/10.17487/RFC6598
[rfc1918]: https://doi.org/10.17487/RFC1918
[rfc4193]: https://doi.org/10.17487/RFC4193
[rfc1812]: https://doi.org/10.17487/RFC1812
[hydra]: https://doi.org/10.1145/800213.806531
