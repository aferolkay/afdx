// SPDX-License-Identifier: LGPL-3.0-or-later
package afdx.statistics;

// One collector per simulation. Names and result attributes retain every
// aggregation dimension. Mandatory vectors preserve the raw observations.
simple NetworkStatistics
{
    parameters:
        @class(NetworkStatistics);
        @display("i=block/table");
        @signal[sourceCreationTime*](type=double);
        @signal[sourceCreationLocalTime*](type=double);
        @signal[bagWaitTime*](type=simtime_t);
        @signal[endSystemLatency*](type=simtime_t);
        @signal[schedulingLatency*](type=simtime_t);
        @signal[endToEndLatency*](type=simtime_t);
        @signal[phyStartLocalTime*](type=double);
        @signal[switchQueueingTime*](type=simtime_t);
        @signal[queueLengthBits*](type=double);
        @signal[queueDrops*](type=long);
        @signal[policingDrops*](type=long);
        @signal[tokenCredit*](type=double);
        @signal[tokenDeficit*](type=double);
        @statisticTemplate[latency](record=vector,stats;unit=s;interpolationmode=none);
        @statisticTemplate[timestamp](record=vector,count;unit=s;interpolationmode=none);
        @statisticTemplate[drops](record=vector,count;interpolationmode=none);
        @statisticTemplate[credit](record=vector,min,max;unit=b;interpolationmode=none);
        @statisticTemplate[occupancy](record=vector,timeavg,max;unit=b;interpolationmode=sample-hold);
}
