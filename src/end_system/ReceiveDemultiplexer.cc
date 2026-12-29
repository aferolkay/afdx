#include "ReceiveDemultiplexer.h"

#include "messages/AFDXMessage_m.h"
#include "omnetpp/checkandcast.h"
#include "omnetpp/clog.h"

namespace afdx {

    Define_Module(ReceiveDemultiplexer);

    void ReceiveDemultiplexer::handleMessage(omnetpp::cMessage *msg)
    {
        auto *frame = omnetpp::check_and_cast<AFDXMessage *>(msg);

        switch (frame->getEtherType()) {
            case 0x0800:
                send(frame, "dataOut");
                break;
            
            case 0x88F7:
                send(frame, "ptpOut");
                break;
                
            default:
                EV_WARN << "Dropping frame with unsupported EtherType " << frame->getEtherType() << "\n";
                delete frame;
                break; 
        }

        return;
    }

} /* namespace afdx */