//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package afdx.sink;

import org.omnetpp.queueing.Sink;

simple Sink_ext extends Sink
{
    @class(Sink_ext);
    @signal[endToEndLatency](type="simtime_t");
    @statistic[endToEndLatency](title="Time from source creation to frame reception";record=vector?,mean,max;unit=s;interpolationmode=none);
}
