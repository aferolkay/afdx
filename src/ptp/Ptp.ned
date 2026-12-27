package afdx.ptp;

simple Ptp
{
    parameters:
        bool enabled = default(false);

        int masterId = default(0);
        string clockModule = default("^.clock");

        double syncInterval @unit(s) = default(128ms);
        double responseTimeout @unit(s) = default(10ms);

        int syncVirtualLinkId = default(-1);
        int delayReqVirtualLinkId = default(-1);

        @class(afdx::Ptp);
        @display("i=block/timer");

    gates:
        input in;
        output out;
}