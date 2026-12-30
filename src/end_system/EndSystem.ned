//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

package afdx.end_system;

import ned.DatarateChannel;
import afdx.topology.Cable;
import afdx.marshalling.AFDXMarshall;
import afdx.sink.Sink_ext;
import afdx.source.Source_ext;
import afdx.mac.MAC;
import afdx.redundancy.RedundancyChecker;
import afdx.frame_validation.IntegrityChecker;
import afdx.queueing.PassiveQueue;
import afdx.regulation.RegulatorLogic;
import afdx.redundancy.RedundancyController;
import afdx.ptp.Ptp;
import inet.clock.model.SettableClock;
import afdx.end_system.ReceiveDemultiplexer;
import afdx.statistics.ClockRecorder;

//
// This module represents an EndSystem device in an AFDX network. It has two
// separate ethernet interfaces which should be attached to different networks
//

module EndSystem
{
    @display("i=device/device;bgb=243.47353,117.4275,white");
    int messageCount = default(0);

    gates:
        inout ethPortA @labels(Cable);//@labels(eth100);
        inout ethPortB @labels(Cable);// @labels(eth100);
    submodules:
        clock: SettableClock {
            oscillator.nominalTickLength = default(10ns);
            initialOscillatorCompensation = default(0ppm);
            defaultOverdueClockEventHandlingMode = default("error");
            @display("p=30,110;i=block/timer");
        }
        clockRecorder: ClockRecorder {
            clockModule = default("^.clock");
            @display("p=105,110;i=block/table");
        }
        messageSource[messageCount]: Source_ext {
            @display("p=29.895533,33.396812,c,10,10");
        }
        latencyTechTx: org.omnetpp.queueing.Delay {
            @display("p=98.30513,33.396812");
        }
        messageSink: Sink_ext {
            @display("p=29.895533,79.99075");
        }
        latencyTechRx: org.omnetpp.queueing.Delay {
            @display("p=98.30513,79.99075");
        }
        macB: MAC {
            @display("p=218.0246,58.71644");
            clockModule = default("^.clock"); // EndSystem.clock
            ptpTimestampingEnabled = default(true);
            ptpInterfaceId = default(2);
        }
        macA: MAC {
            @display("p=218.0246,33.682297");
            clockModule = default("^.clock"); // EndSystem.clock
            ptpTimestampingEnabled = default(true);
            ptpInterfaceId = default(1);
        }
        txQueueA: PassiveQueue {
            @display("p=182.74922,16.385983");
        }
        txQueueB: PassiveQueue {
            @display("p=184.11472,43.46837");
        }
        integrityCheckerA: IntegrityChecker {
            @display("p=186.84572,66.68185");
        }
        integrityCheckerB: IntegrityChecker {
            @display("p=188.89397,93.30907");
        }
        regulatorLogic: RegulatorLogic {
            @display("p=125.50738,41.476685");
        }
        redundancyChecker: RedundancyChecker {
            @display("p=156.74956,79.99075");
        }
        redundancyController: RedundancyController {
            @display("p=156.80475,33.454716");
        }
        afdxMarshall[messageCount]: AFDXMarshall {
            @display("p=67.33228,41.476685,c,10,10");
        }
        ptp: Ptp {
            clockModule = default("^.clock");
            @display("p=72.7,63.1;i=block/timer");
        }
        rxDemultiplexer: ReceiveDemultiplexer {
            @display("p=115,80");
        }
    connections:
        ethPortA <--> macA.eth;
        ethPortB <--> macB.eth;
        txQueueA.out++ --> macA.in++;
        txQueueB.out++ --> macB.in++;
        macA.out --> integrityCheckerA.in;
        macB.out --> integrityCheckerB.in;

        for i=0..messageCount-1 {
            messageSource[i].out --> Cable {  datarate = parent.messageSource[i].baudrate; length = 0m; } --> afdxMarshall[i].in;
            afdxMarshall[i].out --> latencyTechTx.in++;
        }
        ptp.out --> regulatorLogic.in++;
        latencyTechTx.out --> regulatorLogic.in++;
        redundancyChecker.out --> latencyTechRx.in++;
        latencyTechRx.out --> rxDemultiplexer.in;
        rxDemultiplexer.dataOut --> messageSink.in++;
        rxDemultiplexer.ptpOut --> ptp.in;
        regulatorLogic.out --> redundancyController.in++;
        redundancyController.outA --> txQueueA.in++;
        redundancyController.outB --> txQueueB.in++;
        integrityCheckerA.out --> redundancyChecker.inA;
        integrityCheckerB.out --> redundancyChecker.inB;
}
