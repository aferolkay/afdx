package afdx.statistics;

simple ClockRecorder
{
    parameters:
        bool enabled = default(true);
        string clockModule = default("^.clock");
        double sampleInterval @unit(s) = default(1ms);

        @class(ClockRecorder);
        @display("i=block/table");
}