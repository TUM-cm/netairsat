//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Routing.Central;

//
// The mechanism of the central control plane (docs/design.md,
// table-based routing), the controller of CentralRouting:
//  - recomputes on every linkStateChanged of the LinkStateService (batched per
//    simulation time) and every recomputeInterval (0: on changes only);
//  - builds the RoutingGraph from the link state view (enabled, not draining
//    links; satellites and terminals in mode "router" relay), asks the policy,
//    and installs the result through the installers (one per address family,
//    by default IPv4 and IPv6);
//  - with checkForwarding, follows the installed routing tables from every
//    node towards every destination terminal after each installation: every
//    hop must leave by an interface of a usable link, agree with the policy,
//    and reach the destination without a loop; problems are logged, counted
//    and, with checkFatal, stop the run;
//  - records per recomputation its wall-clock time, the routes changed and the
//    terminal pairs reachable, and per terminal pair the path's delay and hop
//    count (on a path change and at most every pairStatsInterval) and the
//    number of path changes.
//
simple CentralRoutingController
{
    parameters:
        double recomputeInterval @unit(s) = default(1s);

        string linkStateModule = default("^.^.linkState");
        string addressingModule = default("^.^.addressing");
        string policyModule = default("^.policy");
        string installerModules = default("^.ipv4 ^.ipv6");    // space-separated

        bool checkForwarding = default(true);
        bool checkFatal = default(false);

        // the forwarding check at most this often (0: after every
        // recomputation); it costs nodes x terminals routing table lookups
        double checkInterval @unit(s) = default(0s);

        double pairStatsInterval @unit(s) = default(10s);

        @display("i=block/control");

        @signal[recomputationTime](type=double);
        @signal[routesChanged](type=long);
        @signal[reachablePairs](type=long);
        @signal[unreachablePairs](type=long);
        @signal[forwardingProblems](type=long);

        @statistic[recomputationTime](title="route recomputation wall-clock time"; source=recomputationTime; record=stats,max; unit=s);
        @statistic[routesChanged](title="routes added, changed or removed per recomputation"; source=routesChanged; record=vector,stats,sum);
        @statistic[reachablePairs](title="reachable terminal pairs"; source=reachablePairs; record=vector,timeavg,min; interpolationmode=sample-hold);
        @statistic[unreachablePairs](title="unreachable terminal pairs"; source=unreachablePairs; record=vector,timeavg,max; interpolationmode=sample-hold);
        @statistic[forwardingProblems](title="forwarding check problems"; source=forwardingProblems; record=sum,max);
}
