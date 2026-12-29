#ifndef AFDX_RECEIVE_DEMULTIPLEXER_H
#define AFDX_RECEIVE_DEMULTIPLEXER_H

#include <omnetpp.h>

namespace afdx {

class ReceiveDemultiplexer : public omnetpp::cSimpleModule
{
    protected:
        void handleMessage(omnetpp::cMessage *msg) override;
};

} // namespace afdx

#endif