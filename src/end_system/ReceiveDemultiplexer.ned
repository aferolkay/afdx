package afdx.end_system;

simple ReceiveDemultiplexer
{
    parameters:
        @class(ReceiveDemultiplexer);
        @display("i=block/fork");

    gates:
        input in;
        output dataOut;
        output ptpOut;
}