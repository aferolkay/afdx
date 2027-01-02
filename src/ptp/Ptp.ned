package afdx.ptp;

simple Ptp
{
    parameters:
        bool enabled = default(false);

        int masterId = default(0);
        string clockModule = default("^.clock");

        // Master: first Sync release delay. Slave: request delay after receiving Sync.
        // Negative retains the legacy first-Sync delay of one syncInterval.
        double offset @unit(s) = default(-1s);
        double syncInterval @unit(s) = default(128ms);
        double responseTimeout @unit(s) = default(5ms);

        int syncVirtualLinkId = default(-1);
        int delayReqVirtualLinkId = default(-1);

        double bag @unit(s) = default(1ms);

        // Ethernet frame including header and FCS.
        // Excludes preamble/SFD and inter-frame gap.
        int syncFrameBytes = default(64);
        int delayReqFrameBytes = default(64);

        bool applyClockCorrection = default(false);

        @class(Ptp);
        @display("i=block/timer");

    gates:
        input in;
        output out;
}