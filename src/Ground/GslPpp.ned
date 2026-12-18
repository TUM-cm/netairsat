//
// Copyright (C) 2026 Technical University of Munich
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package netairsat.Ground;

import inet.linklayer.ppp.Ppp;

//
// INET's Ppp with a fix for links that are disconnected and connected at
// runtime (the GSLs), see GslPpp.h.
//
simple GslPpp extends Ppp
{
    parameters:
        @class(GslPpp);
}
