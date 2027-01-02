//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//


package afdx.regulation;

//
// TODO auto-generated module
//
simple RegulatorLogic
{
    @display("i=block/mac");
    string clockModule = default("^.clock");        // The path to the clock module. The default value is a
                                                    // relative path to the clock module in the parent module.
    int maxVLIDQueueSize = default(1000);
    bool bagRegulationEnabled = default(true);

    gates:
        input in[];
        output out;
}
