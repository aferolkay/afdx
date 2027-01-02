#include "Ptp.h"

#include <algorithm>

#include "inet/clock/common/ClockEvent_m.h"
#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/model/SettableClock.h"
#include "inet/common/InitStages.h"
#include "inet/common/ModuleAccess.h"
#include "omnetpp/cexception.h"
#include "omnetpp/checkandcast.h"
#include "omnetpp/regmacros.h"

#include "messages/PtpMessage_m.h"
#include "ptp/PtpTime.h"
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

        if (delayReqTimer != nullptr) {
            if (delayReqTimer->getClock() != nullptr)
                clock->cancelClockEvent(delayReqTimer);
            cancelAndDelete(delayReqTimer);
        }

        if (delayRespTimer != nullptr) {
            if (delayRespTimer->getClock() != nullptr)
                clock->cancelClockEvent(delayRespTimer);

            cancelAndDelete(delayRespTimer);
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

        auto& round = roundIt->second;
        
        if (round.responseQueued || clock->getClockTime() >= round.responseDeadline) {
            EV_INFO << "Ignoring late DelayReq timestamp: slave=" << slaveId
                    << ", round=" << roundId
                    << ", interface=" << interfaceId
                    << "\n";

            return;
        }
        
        auto& timestamp = round.slaves[slaveId];

        if (timestamp.hasT4) {
            /* The latter duplicate message */
            return;
        }

        timestamp.t4Ticks = ticks;
        timestamp.hasT4 = true;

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

        if (state.hasT3) {
            /* The first duplicate message already filled */
            return;
        }

        state.t3Ticks = ticks;
        state.hasT3 = true;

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

            offset = par("offset");
            syncInterval = par("syncInterval");
            responseTimeout = par("responseTimeout"); 

            syncVirtualLinkId = par("syncVirtualLinkId").intValue();
            delayReqVirtualLinkId = par("delayReqVirtualLinkId").intValue();

            bag = par("bag");
            syncFrameBytes = par("syncFrameBytes").intValue();
            delayReqFrameBytes = par("delayReqFrameBytes").intValue();
            applyClockCorrection = par("applyClockCorrection").boolValue();
            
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
            
            if (!enabled) return;
            if (!masterRole) {
                delayReqTimer = new inet::ClockEvent("ptpDelayReqTimer");
                return;
            }

            /* by this stage, clock initialization is complete */
            syncTimer = new inet::ClockEvent("ptpSyncTimer");
            delayRespTimer = new inet::ClockEvent("ptpDelayRespTimer");

            inet::clocktime_t startTime = syncInterval + offset;
            
            if (startTime < clock->getClockTime()) {
                throw omnetpp::cRuntimeError("Initial clock time can't be larger than any VL's offset.");
            }
            
            nextSyncTime = startTime;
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

        if (delayRespTimer != nullptr && msg == delayRespTimer) {
            sendDelayResp(responseRoundId);
 
            return;
        }

        if (delayReqTimer != nullptr && msg == delayReqTimer) {
            sendDelayReq(pendingRequestRoundId);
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

                case PTP_DELAY_RESP:
                    handleDelayResp(frame);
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
        if (delayRespTimer == nullptr || delayRespTimer->getClock() != nullptr) {
            throw omnetpp::cRuntimeError("DelayResp timer is unavailable or a previous response is still pending.");
        }
        
        const uint64_t roundId = nextRoundId++;

        MasterRoundState round;
        round.responseDeadline = clock->getClockTime() + responseTimeout;
        masterRounds.emplace(roundId,round);        
        
        while (masterRounds.size() > 8) {
            masterRounds.erase(masterRounds.begin());
        }

        auto *frame = new PtpMessage("PTP-Sync");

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
        const int maximumFrameBytes = std::max(syncFrameBytes, computeDelayRespFrameBytes());
        const double accountedBits = (maximumFrameBytes + 20.0) * 8.0;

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

        responseRoundId = roundId;
        clock->scheduleClockEventAt(round.responseDeadline,delayRespTimer);
                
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

        if (frame->getRxClockGeneration() != clockGeneration) {
            EV_WARN << "Ignoring Sync captured before the latest clock step: ES="
                    << esId
                    << ", round=" << frame->getRoundId()
                    << "\n";

            delete frame;
            return;
        }

        SlaveRoundState state;
        state.t1Ticks = frame->getT1Ticks();
        state.t2Ticks = frame->getRxTimestampTicks();
        state.interfaceId = rxInterface;
        state.clockGeneration = clockGeneration;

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

        if (offset > 0) {
            if (delayReqTimer->getClock() != nullptr)
                clock->cancelClockEvent(delayReqTimer);
            pendingRequestRoundId = roundId;
            clock->scheduleClockEventAfter(offset, delayReqTimer);
        }
        else {
            sendDelayReq(roundId);
        }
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

    void Ptp::handleDelayResp(PtpMessage *frame)
    {
        if (masterRole) {
            throw omnetpp::cRuntimeError("DelayResp delivered to the master");
        }

        if (frame->getMasterId() != masterId ||
            frame->getSenderId() != masterId ||
            frame->getVirtualLinkId() != syncVirtualLinkId) {
            throw omnetpp::cRuntimeError("DelayResp from an unexpected master or VL");
        }

        const int count = getParentModule()->getVectorSize();
        if (frame->getResponsesArraySize() != static_cast<size_t>(count)) {
            throw omnetpp::cRuntimeError("DelayResp table size does not match the ES vector.");
        }

        if (esId < 0 || esId >= count) {
            throw omnetpp::cRuntimeError("Local ES index is outside the DelayResp table.");
        }
        
        const uint64_t roundId = frame->getRoundId();
        auto roundIt = slaveRounds.find(roundId);
        if (roundIt == slaveRounds.end()) {
            EV_WARN << "Ignoring DelayResp for unknown or expired round: "
                    << "ES=" << esId
                    << ", round=" << roundId
                    << "\n";
            delete frame;

            return;
        }

        auto &state = roundIt->second;

        if (state.clockGeneration != clockGeneration) {
            EV_WARN << "Ignoring DelayResp from before the latest clock step: ES="
                    << esId
                    << ", round=" << roundId
                    << "\n";

            delete frame;
            return;
        }

        if (state.delayRespReceived) {
            EV_ERROR << "Latter duplicate DelayResp may arrived and this should happen! "
                     << "ES=" << esId
                     << ", round=" << roundId
                     << "\n";
            delete frame;
            return;

        }
        state.delayRespReceived = true;

        const auto& entry = frame->getResponses(esId);
        if (entry.t4Ticks == INVALID_TICK) {
            EV_WARN << "DelayResp contains no t4 for this slave: ES="
                    << esId
                    << ", round=" << roundId
                    << "\n";

            delete frame;
            return;
        }

        if (!state.delayReqQueued || !state.hasT3) {
            EV_ERROR << "Skipping incomplete PTP round: ES=" << esId
                     << ", round=" << roundId << "\n";
            delete frame;

            return;
        }

        state.t4Ticks = entry.t4Ticks;
        state.hasT4 = true;

        state.estimatedOffset = afdx::ptp::calculateOffset(
            state.t1Ticks, 
            state.t2Ticks, 
            state.t3Ticks, 
            state.t4Ticks);
        state.hasOffset = true;

        EV_INFO << "PTP offset calculated: ES=" << esId
            << ", round=" << roundId
            << ", offset=" << state.estimatedOffset
            << "\n";

        if (applyClockCorrection) {
            applyCalculatedOffset(roundId);
        }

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

    void Ptp::sendDelayResp(uint64_t roundId) 
    {
        if (!masterRole) {
            throw omnetpp::cRuntimeError("Only master may send delayResp");
        }

        auto it = masterRounds.find(roundId);
        if (it == masterRounds.end()) {
            throw omnetpp::cRuntimeError("Cannot send DelayResp for unknown round");
        }

        auto& round = it->second;

        if (round.responseQueued) {
            return;
        }

        /* lock further operations on this round */
        round.responseQueued = true;

        const int count = getParentModule()->getVectorSize();
        
        auto *frame = new PtpMessage("PTP-DelayResp");

        frame->setPtpMessageType(PTP_DELAY_RESP);
        frame->setRoundId(roundId);
        frame->setMasterId(masterId);
        frame->setSenderId(esId);

        frame->setVirtualLinkId(syncVirtualLinkId);
        frame->setEquipmentId(esId);
        frame->setByteLength(computeDelayRespFrameBytes());
        frame->setSeqNum(0);

        frame->setHasT1(false);
        frame->setHasRxTimestamp(false);
        frame->setTxInterfaceId(0);

        frame->setResponsesArraySize(count);
        for (int esId = 0; esId < count; esId++) {
            PtpDelayResponseEntry entry; entry.t4Ticks = INVALID_TICK;

            for (;;) {
                if (esId == masterId) {
                    break;
                }

                auto slaveIt = round.slaves.find(esId);
                if (slaveIt == round.slaves.end()) {
                    break;
                }

                const auto& timestamp = slaveIt->second;

                if (timestamp.hasT4 == false) {
                    break;
                }

                entry.t4Ticks = timestamp.t4Ticks;

                break;
            }

            frame->setResponses(esId, entry);
            
            EV_INFO << "DelayResp entry: round=" << roundId
                    << ", esId=" << esId
                    << ", t4ATicks=" << entry.t4Ticks
                    << "\n";
        }

        const int maximumFrameBytes =std::max(syncFrameBytes, computeDelayRespFrameBytes());
        const double accountedBits = (maximumFrameBytes + 20.0) * 8.0;
        frame->setRho(accountedBits / bag.dbl());
        frame->setSigma(2.0 * accountedBits);
        frame->setBagValue(bag.dbl());

        NetworkStatistics::get(this)->recordSource(syncVirtualLinkId, frame->getCreationTime());

        EV_INFO << "Queuing PTP DelayResp: round=" << roundId
                << ", entries=" << count
                << ", frameBytes=" << frame->getByteLength()
                << ", clockTime=" << clock->getClockTime()
                << "\n";

        send(frame, "out");
    }

    int Ptp::computeDelayRespFrameBytes() const
    {
        constexpr size_t BYTES_ETH_HEADER_AND_FCS = 18;
        constexpr int64_t BYTES_PTP_COMMON_HEADER = 1; /* Ptp Message Type */
        constexpr size_t BYTES_ES_TIMESTAMP_ENTRY = 4;
        
        const int count = getParentModule()->getVectorSize(); /* # endsystems */
        const int64_t bytes = BYTES_ETH_HEADER_AND_FCS + BYTES_PTP_COMMON_HEADER + count * BYTES_ES_TIMESTAMP_ENTRY;

        if (count <= 0 || bytes > 1518) {
            throw omnetpp::cRuntimeError("Aggregated DelayResp does not fit in one Ethernet frame.");
        }

        return static_cast<int>(std::max<int64_t>(64, bytes));
    }

    void Ptp::applyCalculatedOffset(uint64_t roundId)
    {
        if (!enabled || masterRole) {
            throw omnetpp::cRuntimeError("Clock correction requires an enabled slave.");
        }

        auto it = slaveRounds.find(roundId);
        if (it == slaveRounds.end()) {
            throw omnetpp::cRuntimeError("Cannot apply correction for an unknown round.");
        }

        auto& state = it->second;
        if (state.correctionApplied) {
            return;
        }

        if (!state.hasOffset || !state.hasT3 || !state.hasT4) {
            throw omnetpp::cRuntimeError("Cannot apply correction with incomplete timestamps");
        }

        if (state.clockGeneration != clockGeneration) {
            return;
        }

        if (!haveAcceptedRound || roundId != lastAcceptedRound) {
            EV_WARN << "Not applying an older round's offset: ES=" << esId
                    << ", round=" << roundId << "\n";
            
            return;
        }

        const auto before = clock->getClockTime();
        const auto requestedTime = before - state.estimatedOffset;

        const auto compensation = inet::ppm(clock->getOscillatorCompensation().toPpm());

        clock->setClockTime(requestedTime, compensation, false);
        state.correctionApplied = true;

        const auto after = clock->getClockTime();
        if (after != before) {
            clockGeneration++;
        }

        EV_INFO << "PTP clock correction: ES=" << esId
                << ", round=" << roundId
                << ", estimatedOffset=" << state.estimatedOffset
                << ", before=" << before
                << ", requested=" << requestedTime
                << ", after=" << after
                << ", appliedChange=" << (after - before)
                << ", clockGeneration=" << clockGeneration
                << "\n";
    }


    void Ptp::validityCheck()
    {
        if (esId < 0)                           throw omnetpp::cRuntimeError("PTP requires an indexed EndSystem parent module");
        if (masterId < 0)                       throw omnetpp::cRuntimeError("masterId must be nonnegative.");
        if (offset < 0 && offset != -1)         throw omnetpp::cRuntimeError("offset must be nonnegative or -1s for legacy timing.");
        if (!masterRole && offset >= responseTimeout) throw omnetpp::cRuntimeError("Slave offset must be below responseTimeout.");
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