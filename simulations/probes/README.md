INET probes
===

Small hand-made networks that try out how INET 4.7 behaves where the design
([docs/design.md](../../docs/design.md)) depends on it. They don't need a
snapshot or a generated shell. Each probe is one config in
[omnetpp.ini](omnetpp.ini); the answers decided details of the design.

## Running

Build the project as usual (see the top-level README), then from this folder:

    INET_ROOT=/path/to/inet-4.7.0 ./runall                  # every probe
    INET_ROOT=/path/to/inet-4.7.0 ./runall P1_DisabledChannel

For each config this writes, under `simulations/results/probes/`:
- `<config>.log`: the findings (the script's actions, dumps of interfaces,
  queues and routing tables, interface state changes, every drop with its
  reason, the hooks' actions, and a summary at the end of the run);
- `<config>.out`: Cmdenv's output, including any error that stopped the run
  (an error can itself be the answer, e.g. a configurator rejecting an XML
  element).

A single probe can also be run in Qtenv, from `simulations/`:
`./run -f probes/omnetpp.ini -c <config>` (with `INET_ROOT` set).

## The probes

| Probe | Config | Question | Where the answer shows |
| --- | --- | --- | --- |
| P1 | `P1_DisabledChannel` | A channel disabled at runtime (as the topology builder does with an ISL): does `Ppp` drop the carrier? What happens to the frames in transmission and queued? | `watch` lines (carrier, queue) and interface state changes around 1 s and 2 s; drops with reasons; the flow summary (`lostWithoutTrace` > 0: frames vanished in the disabled channel) |
| P2 | `P2_GslDisconnect` | A GSL disconnected at runtime with a frame on it and frames queued (5 Mbps link, 8 Mbps offered), connected to another satellite at once | `state` lines at 0.99 s / 1 s, drops at 1 s, whether the run continues at all (`.out`), the flow summary |
| P3 | `P3_GslAddressing` | Do the GSL interfaces (unconnected at initialization) get an `Ipv4InterfaceData`, and addresses from the configurator, with the shells' settings? | the dump of r1, r2, r3 (`gsl0`) |
| P4 | `P4_UnnumberedRoutes` | Routes with no gateway over PPP / GSL interfaces without addresses, both ways | ping and UDP counts per link in the summary; `PingApp`'s scalars (`.sca`); drops |
| P5 | `P5_QueueDefaults` | The default queue of the PPP interfaces: type and capacity | the `queue` lines of the dumps |
| P6 | `P6a_SiteManualRoutes`, `P6b_SiteStaticRoutes`, `P6c_SiteAutoroute` | Can the configurator address a site behind a ground station from the station's prefix and give it its routes, while the satellites stay without the configurator's routes? (a: manual routes only, b: automatic routes everywhere, c: automatic routes restricted by `<autoroute>`) | the dumps (routes of siteA, siteB, gs, sat1, sat2; addresses of the `gsl0` interfaces), the pings from siteA, errors in `.out` |
| P7 | `P7a_Ipv6OverPpp`, `P7b_Ipv6GslHandover` | IPv6 (dual stack) over PPP: addresses, neighbour discovery, router advertisements, duplicate address detection; over a GSL connected at runtime with routes without a next hop, moved to another satellite at 10 s | the dumps (IPv6 addresses and routes), the counts of ND packets per link in the summary, ping / flow results, drops around 10 s |
| P8 | `P8a`-`P8d`, `P8h` (IPv4), `P8e`-`P8g` (IPv6) | A netfilter hook on a forwarded packet: setting the output interface by an interface request (prerouting and forward hook); queue and reinject after a delay; copies injected into the node's link-layer dispatcher; two hooks at one point | message counts per link (r1 -> r3 -> r5 instead of r1 -> r2), the hooks' lines, the flow summary (P8d / P8g: about twice as many received as sent) |
| P2b, P4b | `P2b_GslHandoverFixed`, `P4b_UnnumberedRoutesFixed` | Follow-ups: P2 and P4 with the fixes, `GslPppInterface` (the GSL interfaces' default now; P2 itself keeps INET's `PppInterface` to reproduce the problem) and IPv4 addresses on the GSL interfaces (script action `address`) | transmission resumes after the handover (messages r1 -> r3), the flow summary (`lostWithoutTrace` near 0), the pings answered (P4b) |
| P7c | `P7c_Ipv6GslHandoverLogged` | Follow-up: why IPv6 fails after a GSL handover (P7b) | INET's IPv6 and neighbour discovery log of r1, r2, r3 in `<config>.out` around 10 s |
| P9 | `P9a_Ipv6HeaderInsertRemove`, `P9b_Ipv6HeaderToHost` | A routing extension header of our own type (routing type 253) inserted, updated in transit and removed: counted in the length, not rejected on the way; and left on the packet up to the host | the hooks' lines (packet and header lengths before and after), the flow summary |

Not probed here: IPv4-in-IPv6 encapsulation at the terminals. It is part of
the forwarding framework itself (`ForwardingHook`'s `encapsulateIpv4`,
verified with `SiteTunnelTest`): it feeds the
datagram back through the node's network-layer dispatcher, where P8d / P8g
tried the link-layer one.

## Modules

In `src/Probes/` (package `netairsat.Probes`), for the probes only:
- `ProbeMonitor`: runs a script of actions (connect, disconnect, disable,
  routes, dumps, interface watches) and records drops, interface state
  changes and messages per link, and one flow's losses; see its NED file;
- `ProbeHook`: a netfilter hook on IPv4 or IPv6 that observes, redirects,
  holds, replicates or edits the extension headers of the packets for one
  destination;
- `ProbeRouter`: a `GslRouter` with optional `ProbeHook`s connected to its
  link-layer dispatcher.

They are built with the project (against INET 4.7); a summary of their results
is in [docs/design.md](../../docs/design.md#inet-behaviour-the-design-relies-on).
