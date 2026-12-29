#include "Ptp.h"

#include "inet/clock/common/ClockEvent_m.h"
#include "inet/clock/model/SettableClock.h"
#include "inet/common/InitStages.h"
#include "inet/common/ModuleAccess.h"
#include "omnetpp/cexception.h"
#include "omnetpp/checkandcast.h"
#include "omnetpp/regmacros.h"

#include "messages/PtpMessage_m.h"
#include "statistics/NetworkStatistics.h"

namespace afdx {

    Define_Module(Ptp);

    Ptp::~Ptp()
    {
        if (syncTimer != nullptr) {
            if (syncTimer->getClock() != nullptr)
                clock->cancelClockEvent(syncTimer);

            cancelAndDelete(syncTimer);
        }
    }

    void Ptp::recordDelayReqRx(uint64_t roundId, int slaveId, int interfaceId, uint32_t ticks) {
        
        Enter_Method("recordDelayReqRx");
        
        if (!enabled || !masterRole) {
            throw omnetpp::cRuntimeError("DelayReq RX timestamp delivered to an inactive or slave Ptp module.");
        }

        if (interfaceId != 1 && interfaceId != 2) {
            throw omnetpp::cRuntimeError("Invalid interface for DelayReq RX timestamp.");
        }

        // EndSystems are members of the same indexed module vector.
        const int numberOfEndSystems = getParentModule()->getVectorSize();

        if (slaveId < 0 || slaveId >= numberOfEndSystems || slaveId == esId) {
            throw omnetpp::cRuntimeError("Invalid slave ID for DelayReq RX timestamp.");
        }

        auto roundIt = masterRounds.find(roundId);
        if (roundIt == masterRounds.end()) {
            EV_WARN << "Ignoring DelayReq RX timestamp for unknown or expired round: master=" << esId
                    << ", slave=" << slaveId
                    << ", round=" << roundId
                    << ", interface=" << interfaceId
                    << "\n";
            return;
        }

        auto& timestamps = roundIt->second.slaves[slaveId];
        const int index = interfaceId - 1;

        // Preserve the first arrival if the same plane delivers
        // another copy of this request.
        if (timestamps.hasT4[index]) {

            EV_ERROR << "Incoming duplicate DelayReq RX timestamp: slave="
                     << slaveId
                     << ", round=" << roundId
                     << ", interface=" << interfaceId
                     << "\n";
            throw omnetpp::cRuntimeError("Duplicate DelayReq Rx on the same interface.");
        }

        timestamps.t4Ticks[index] = ticks;
        timestamps.hasT4[index] = true;

        EV_INFO << "PTP t4 stored: master=" << esId
                << ", slave=" << slaveId
                << ", round=" << roundId
                << ", interface=" << interfaceId
                << ", t4Ticks=" << ticks
                << "\n";
    }

    void Ptp::recordDelayReqTx(uint64_t roundId, int interfaceId, uint32_t ticks)
    {
        Enter_Method("recordDelayReqTx");

        if (!enabled || masterRole) {
            throw omnetpp::cRuntimeError("DelayReq TX timestamp delivered to an inactive or master Ptp module.");
        }

        if (interfaceId != 1 && interfaceId != 2) {
            throw omnetpp::cRuntimeError("Invalid interface for DelayReq TX timestamp.");
        }

        auto it = slaveRounds.find(roundId);
        if (it == slaveRounds.end()) {
            // The existing bounded history may have removed a very old
            // round while its request was delayed in a queue.
            EV_WARN << "Ignoring late DelayReq TX timestamp: ES=" << esId
                    << ", round=" << roundId
                    << ", interface=" << interfaceId
                    << "\n";
            return;
        }

        auto& state = it->second;
        if (!state.delayReqQueued) {
            throw omnetpp::cRuntimeError("DelayReq transmitted before being marked queued.");
        }

        const int index = interfaceId - 1;
        if (state.hasT3[index]) {
            throw omnetpp::cRuntimeError("Duplicate DelayReq TX timestamp for the same round and interface.");
        }

        state.t3Ticks[index] = ticks;
        state.hasT3[index] = true;

        EV_INFO << "PTP t3 stored: ES=" << esId
                << ", round=" << roundId
                << ", interface=" << interfaceId
                << ", t3Ticks=" << ticks
                << "\n";
    }

    void Ptp::initialize(int stage)
    {
        if (stage == inet::INITSTAGE_LOCAL) {
            
            enabled = par("enabled").boolValue();
            masterId = par("masterId").intValue();

            syncInterval = par("syncInterval");
            responseTimeout = par("responseTimeout"); 

            syncVirtualLinkId = par("syncVirtualLinkId").intValue();
            delayReqVirtualLinkId = par("delayReqVirtualLinkId").intValue();

            bag = par("bag");
            syncFrameBytes = par("syncFrameBytes").intValue();
            delayReqFrameBytes = par("delayReqFrameBytes").intValue();
            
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

        if (stage == inet::INITSTAGE_APPLICATION_LAYER) {
            
            if (!enabled || !masterRole) {
                return;
            }

            /* by this stage, clock initialization is complete */
            syncTimer = new inet::ClockEvent("ptpSyncTimer");

            nextSyncTime = clock->getClockTime() + syncInterval;
            clock->scheduleClockEventAt(nextSyncTime, syncTimer);
        }
    }

    void Ptp::handleMessage(omnetpp::cMessage *msg)
    {
        if (!enabled) {
            delete msg;
            return;
        }

        /* handle periodic sync initiative when master */
        if (syncTimer != nullptr && msg == syncTimer) {
            sendSync();

            nextSyncTime += syncInterval;
            clock->scheduleClockEventAt(nextSyncTime, syncTimer);
            
            return;
        }

        if (msg->arrivedOn("in")) {
            auto *frame = omnetpp::check_and_cast<PtpMessage *>(msg);

            if (frame->getEtherType() != 0x88F7) {
                throw omnetpp::cRuntimeError("Non-PTP frame delivered to Ptp module.");
            }

            switch (frame->getPtpMessageType()) {
                case PTP_SYNC:
                    handleSync(frame);
                    break;

                case PTP_DELAY_REQ:
                    handleDelayReq(frame);
                    break;
                
                default:
                    throw omnetpp::cRuntimeError("PTP message type %d is not implemented yet.", frame->getPtpMessageType());
            }

            return;
        }

        throw omnetpp::cRuntimeError("PTP received message '%s', but message handling has not been implemented yet.", msg->getName());
    }

    void Ptp::sendSync()
    {
        auto *frame = new PtpMessage("PTP-Sync");

        const uint64_t roundId = nextRoundId++;
        masterRounds.emplace(roundId, MasterRoundState{});
        while (masterRounds.size() > 8) {
            masterRounds.erase(masterRounds.begin());
        }

        frame->setPtpMessageType(PTP_SYNC);
        frame->setRoundId(roundId);
        frame->setMasterId(masterId);
        frame->setSenderId(esId);

        frame->setVirtualLinkId(syncVirtualLinkId);
        frame->setEquipmentId(esId);
        frame->setByteLength(syncFrameBytes);

        /* This value is being overwritten in redundancy controller */
        frame->setSeqNum(0);

        frame->setBagValue(bag.dbl());

        /* Match TrafficPolicy's accounting: frame bytes + 8-byte preamble/SFD + 12-byte IFG. */
        const double accountedBits = (syncFrameBytes + 20.0) * 8.0;

        frame->setRho(accountedBits / bag.dbl());
        frame->setSigma(2.0 * accountedBits);

        frame->setHasT1(false);
        frame->setT1Ticks(0);
        frame->setHasRxTimestamp(false);

        NetworkStatistics::get(this)->recordSource(syncVirtualLinkId, frame->getCreationTime());

        EV_INFO << "Queuing PTP Sync: round=" << frame->getRoundId()
                << ", master=" << masterId
                << ", VL=" << syncVirtualLinkId
                << ", clockTime=" << clock->getClockTime()
                << "\n";

        send(frame,"out");
    }

    void Ptp::handleSync(PtpMessage *frame)
    {
        if (masterRole) {
            throw omnetpp::cRuntimeError("Master shouldn't receive SYNC message");
        }

        if (frame->getMasterId() != masterId ||
            frame->getSenderId() != masterId ||
            frame->getVirtualLinkId() != syncVirtualLinkId) {
            throw omnetpp::cRuntimeError("Sync from an unexpected master or VL.");
        }

        if (!frame->getHasT1()) {
            throw omnetpp::cRuntimeError("Received Sync has no t1 timestamp.");
        }

        if (!frame->getHasRxTimestamp()) {
            throw omnetpp::cRuntimeError("Received Sync has no MAC reception timestamp.");
        }

        const int rxInterface = frame->getRxInterfaceId();
        if(rxInterface != 1 && rxInterface != 2) {
            throw omnetpp::cRuntimeError("Received Sync has an invaild reception interface.");
        }

        const uint64_t roundId = frame->getRoundId();

        if (haveAcceptedRound && roundId <= lastAcceptedRound) {
            EV_INFO << "Ignoring duplicate/stale Sync: ES=" << esId << ", round=" << roundId << "\n";

            delete frame;
            return;
        }

        SlaveRoundState state;
        state.t1Ticks = frame->getT1Ticks();
        state.t2Ticks = frame->getRxTimestampTicks();
        state.interfaceId = rxInterface;

        slaveRounds.emplace(roundId, state);
        haveAcceptedRound = true;
        lastAcceptedRound = roundId;

        while (slaveRounds.size() > 8) {
            slaveRounds.erase(slaveRounds.begin());
        }

        EV_INFO << "PTP Sync stored: ES=" << esId
            << ", round=" << frame->getRoundId()
            << ", interface=" << rxInterface
            << ", t1Ticks=" << frame->getT1Ticks()
            << ", t2Ticks=" << frame->getRxTimestampTicks()
            << "\n";

        delete frame;

        sendDelayReq(roundId);
    }

    void Ptp::handleDelayReq(PtpMessage *frame)
    {
        if (!masterRole) {
            throw omnetpp::cRuntimeError("DelayReq delivered to a slave.");
        }

        if (frame->getMasterId() != esId || frame->getSenderId() < 0 || frame->getSenderId() == esId) {
            throw omnetpp::cRuntimeError("DelayReq has invalid master or sender identity.");
        }

        if (!frame->getHasRxTimestamp()) {
            throw omnetpp::cRuntimeError("DelayReq has no MAC reception timestamp.");
        }

        const int interfaceId = frame->getRxInterfaceId();;
        if (interfaceId != 1 && interfaceId != 2) {
            throw omnetpp::cRuntimeError("DelayReq has an invalid receive interface.");
        }

        EV_INFO << "PTP DelayReq received: master=" << esId
            << ", slave=" << frame->getSenderId()
            << ", round=" << frame->getRoundId()
            << ", interface=" << interfaceId
            << ", VL=" << frame->getVirtualLinkId()
            << ", processingSimulationTime=" << omnetpp::simTime()
            << ", t4Ticks=" << frame->getRxTimestampTicks()
            << "\n";

        delete frame;
    }

    void Ptp::sendDelayReq(uint64_t roundId)
    {
        if (masterRole) {
            throw omnetpp::cRuntimeError("Master must not generate DelayReq.");
        }

        auto it = slaveRounds.find(roundId);
        if (it == slaveRounds.end()) {
            throw omnetpp::cRuntimeError("Cannot generate DelayReq without stored Sync state.");
        }

        auto& state = it->second;

        if (state.delayReqQueued) {
            return;
        }

        auto *frame = new PtpMessage("PTP-DelayReq");

        frame->setPtpMessageType(PTP_DELAY_REQ);
        frame->setRoundId(roundId);
        frame->setMasterId(masterId);
        frame->setSenderId(esId);

        frame->setVirtualLinkId(delayReqVirtualLinkId);
        frame->setEquipmentId(esId);
        frame->setByteLength(delayReqFrameBytes);
        frame->setSeqNum(0);

        frame->setBagValue(bag.dbl());

        const double accountedBits = (delayReqFrameBytes + 20.0) * 8.0;
        frame->setRho(accountedBits / bag.dbl());
        frame->setSigma(2.0 * accountedBits);

        frame->setHasT1(false);
        frame->setHasRxTimestamp(false);

        NetworkStatistics::get(this)->recordSource(delayReqVirtualLinkId, frame->getCreationTime());

        EV_INFO << "Queuing PTP DelayReq: ES=" << esId
                << ", round=" << roundId
                << ", VL=" << delayReqVirtualLinkId
                << ", interface=" << state.interfaceId
                << ", clockTime=" << clock->getClockTime()
                << "\n";

        state.delayReqQueued = true;
        send(frame, "out");
    }

    void Ptp::validityCheck()
    {
        if (esId < 0)                           throw omnetpp::cRuntimeError("PTP requires an indexed EndSystem parent module");
        if (masterId < 0)                       throw omnetpp::cRuntimeError("masterId must be nonnegative.");
        if (syncInterval <= 0)                  throw omnetpp::cRuntimeError("syncInterval must be positive.");
        if (responseTimeout <= 0)               throw omnetpp::cRuntimeError("responseTimeout must be positive.");
        if (responseTimeout >= syncInterval)    throw omnetpp::cRuntimeError("responseTimeout must be smaller than syncInterval.");
        if (bag <= 0)                           throw omnetpp::cRuntimeError("bag must be positive.");
        if (syncInterval < bag)                 throw omnetpp::cRuntimeError("syncInterval must not be smaller than bag.");

        if (syncFrameBytes < 64 || syncFrameBytes > 1518) 
            throw omnetpp::cRuntimeError("syncFrameBytes must be between 64 and 1518.");

        if (delayReqFrameBytes < 64 || delayReqFrameBytes > 1518)
            throw omnetpp::cRuntimeError("delayReqFrameBytes must be between 64 and 1518.");

        // Current RegulatorLogic stores VL IDs in cMessage::kind.
        if (syncVirtualLinkId > 32767 || (!masterRole && delayReqVirtualLinkId > 32767))
            throw omnetpp::cRuntimeError("Current RegulatorLogic requires PTP VL IDs not exceeding 32767.");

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