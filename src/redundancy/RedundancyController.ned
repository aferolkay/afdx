//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package afdx.redundancy;

//
// TODO auto-generated module
//
simple RedundancyController
{
    @signal[bagWaitTime](type="simtime_t");
    @statistic[bagWaitTime](title="Time a frame waited for its BAG release";record=vector?,mean,max;unit=s;interpolationmode=none);
    @display("i=block/fork");
    bool copyToLinkA = default(true);
    bool copyToLinkB = default(true);
    gates:
        input in[];
        output outA;
        output outB;
}
