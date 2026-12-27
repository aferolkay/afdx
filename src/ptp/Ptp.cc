#include "Ptp.h"

#include "inet/clock/model/SettableClock.h"
#include "inet/common/ModuleAccess.h"
#include "omnetpp/cexception.h"
#include "omnetpp/regmacros.h"

namespace afdx {

    Define_Module(Ptp);

    void Ptp::initialize()
    {
        enabled = par("enabled").boolValue();
        masterId = par("masterId").intValue();

        syncInterval = par("syncInterval");
        responseTimeout = par("responseTimeout"); 

        syncVirtualLinkId = par("syncVirtualLinkId").intValue();
        delayReqVirtualLinkId = par("delayReqVirtualLinkId").intValue();

        esId = getParentModule()->getIndex();
        masterRole = (esId == masterId);

        if (!enabled) {
            return;
        }

        validityCheck();

        clock = inet::getModuleFromPar<inet::SettableClock>(par("clockModule"), this);

        EV_INFO << "PTP configured: ES=" << esId
            << ", role=" << (masterRole ? "master" : "slave")
            << ", masterId=" << masterId
            << ", syncInterval=" << syncInterval
            << ", responseTimeout=" << responseTimeout
            << "\n";
    }

    void Ptp::handleMessage(omnetpp::cMessage *msg)
    {
        if (!enabled) {
            delete msg;
            return;
        }

        // Frame processing will be implemented in a later milestone.
        throw omnetpp::cRuntimeError(
            "PTP received message '%s', but message handling has not been implemented yet.",
            msg->getName());
    }

    void Ptp::validityCheck()
    {
        if (esId < 0)                           throw omnetpp::cRuntimeError("PTP requires an indexed EndSystem parent module");
        if (masterId < 0)                       throw omnetpp::cRuntimeError("masterId must be nonnegative.");
        if (syncInterval <= 0)                  throw omnetpp::cRuntimeError("syncInterval must be positive.");
        if (responseTimeout <= 0)               throw omnetpp::cRuntimeError("responseTimeout must be positive.");
        if (responseTimeout >= syncInterval)    throw omnetpp::cRuntimeError("responseTimeout must be smaller than syncInterval.");

        // AFDX VL identifiers are 16-bit values.
        if (syncVirtualLinkId < 0 || syncVirtualLinkId > 0xFFFF)
            throw omnetpp::cRuntimeError("syncVirtualLinkId must be between 0 and 65535.");

        // Only slaves transmit DELAY_REQ messages.
        if (!masterRole) {
            if (delayReqVirtualLinkId < 0 || delayReqVirtualLinkId > 0xFFFF)
                throw omnetpp::cRuntimeError(
                    "A slave's delayReqVirtualLinkId must be between 0 and 65535.");

            if (delayReqVirtualLinkId == syncVirtualLinkId) 
                throw omnetpp::cRuntimeError("A slave's DELAY_REQ VL must differ from the master's Sync VL.");
        }
    }

} // namespace afdx