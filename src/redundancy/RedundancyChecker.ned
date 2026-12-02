//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//


package afdx.redundancy;

//
// TODO auto-generated module
//
simple RedundancyChecker
{
    @display("i=block/join");
    string clockModule = default("^.clock");        // The path to the clock module. The default value is a
                                                    // relative path to the clock module in the parent module.
    bool enabled = default(true);  // whether redundacy checking is enabled/disabled.
    double skewMax @unit(s) = default(20ms);
    gates:
        input inA;
        input inB;
        output out;
}
