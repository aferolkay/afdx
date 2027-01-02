//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#include "MAC.h"
#include "IPassiveQueue.h"

#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/contract/IClock.h"
#include "inet/common/ModuleAccess.h"
#include "omnetpp/cexception.h"
#include "omnetpp/checkandcast.h"
#include "omnetpp/cmessage.h"
#include "omnetpp/cpacket.h"
#include "omnetpp/csimulation.h"
#include "omnetpp/errmsg.h"
#include "omnetpp/simtime.h"

#include "omnetpp/simtime_t.h"
#include "statistics/NetworkStatistics.h"
#include "messages/AFDXMessage_m.h"
#include "messages/PtpMessage_m.h"
#include "ptp/Ptp.h"
#include "ptp/PtpTime.h"
#include <cstdint>

namespace afdx {

    Define_Module(MAC);

    MAC::MAC()
    {
        selectionStrategy = NULL;
        reserved = false;
        endServiceMsg = NULL;
    }

    MAC::~MAC()
    {
        for (auto *msg : pendingReceptions) {
            cancelAndDelete(msg);
        }
        pendingReceptions.clear();
        
        delete selectionStrategy;
        cancelAndDelete(endServiceMsg);
    }

    // when the passive queue block who is connected to this server(MAC) has a new message to send,
    // it first tries to select and in select() there is a isIdle() call. If MAC is not idle, queue won't send message and will
    // wait for a request() call
    // tl;dr: Check IServer.h for usage.
    bool MAC::isIdle()
    {
        return !reserved;
    }

    void MAC::allocate()
    {
        Enter_Method("allocate()");
        lock();
    }

    void MAC::initialize()
    {
        endServiceMsg = new cMessage("end-tx");
        reserved = false;
        selectionStrategy = queueing::SelectionStrategy::create(par("fetchingAlgorithm"), this, true);
        if (!selectionStrategy) {
            error("invalid selection strategy");
        }
        maxFrameAge = par("maxFrameAge");
        enforceSwitchMaxDelay = par("enforceSwitchMaxDelay").boolValue();
        ptpTimestampingEnabled = par("ptpTimestampingEnabled").boolValue();

        clock = inet::getModuleFromPar<inet::IClock>(par("clockModule"), this);

        ptpInterfaceId = par("ptpInterfaceId").intValue();
        if (ptpTimestampingEnabled && (ptpInterfaceId < 1 || ptpInterfaceId > 2)) {
            throw cRuntimeError("PTP timestamping requires ptpInterfaceId 1 or 2.");
        }

        /* This gate setting applies to every packet arriving on the gate.
         * Endpoint MACs will explicitly wait for reception completion below. */
        gate("eth$i")->setDeliverImmediately(ptpTimestampingEnabled);
    }

    /*
    * As long as a real message is received, this function will work periodically.
    * It keeps schedule'in endServiseMsgs whether when an error occured or the message sent-out successfully.
    * If an error occurs, it schedules an endServiceMsg. And this action will request a message from a the queue(block next door) which leads to a trigger from port in
    * */
    void MAC::handleMessage(cMessage *msg)
    {      
        if (msg == endServiceMsg) {
            handleFinishTransmit(msg);
            
            return;
        }

        /* A frame previously delivered at reception start has now reached its scheduled reception-copletion time. */
        if (msg->isSelfMessage()) {
            
            auto it = pendingReceptions.find(msg);
            if (it == pendingReceptions.end()) {
                throw cRuntimeError("Self message arrived for a frame that was not pending!");
            }
            
            pendingReceptions.erase(it);
            handleReceiveFrame(msg);
            
            return;
        }
                
        // received on Ethernet in port
        if (msg->arrivedOn("eth$i")) {
            if (ptpTimestampingEnabled) {
                handleReceptionStart(msg);
            } else {
                handleReceiveFrame(msg);
            }

            return; 
        }

        // frame to be sent to Ethernet out port
        if (msg->arrivedOn("in")) {
            handleTransmitFrame(msg);

            return;
        }

        throw cRuntimeError("MAC[%s] received message from an unplanned gate", this->getName());
    }

    void MAC::lock()
    {
        if (reserved) {
            throw cRuntimeError("MAC[%s] was already locked, an invalid lock request received.", this->getName());
        }
        
        reserved = true;
    }
    
    void MAC::unlock()
    {
        if (!reserved) {
            throw cRuntimeError("MAC[%s] was already unlocked, an invalid unlock request received.", this->getName());
        }

        reserved = false;
    }
    
    void MAC::handleFinishTransmit(cMessage *msg)
    {
        (void) msg; // unused

        unlock();
        
        /* examine all input queues, and request a new frame from a non empty queue */
        int gateId = selectionStrategy->select(); 
        if (gateId < 0) {
            /* all queues empty */
            return;
        }

        EV << "Requesting frame from queue " << gateId << endl;
        cGate *gate = selectionStrategy->selectableGate(gateId);
        auto *queue = check_and_cast<queueing::IPassiveQueue*>(gate->getOwnerModule());
        queue->request(gate->getIndex());
        
        return;
    }
    
    void MAC::handleReceiveFrame(cMessage *msg)
    {
        /* Decapsulation */
        auto *cpkt = check_and_cast<cPacket *>(msg);
        cpkt->setByteLength(cpkt->getByteLength() - 7 - 1); // decrease the size (PREAMBLE + SFD)
        
        // The generic message timestamp is used by existing simulation-time statistics.
        msg->setTimestamp(simTime());

        if (enforceSwitchMaxDelay) {
            auto *frame = check_and_cast<afdx::AFDXMessage *>(msg);

            // The last bit has arrived at this switch's input port.
            frame->setSwitchIngressClockTime(clock->getClockTime());
            frame->setHasSwitchIngressTime(true);
        }
        
        send(msg, "out"); // send out to upper layers
        
        return;
    }
    
    void MAC::handleTransmitFrame(cMessage *msg)
    {
        if (!reserved) {
            throw cRuntimeError("Frame arrived but the MAC was not reserved");
        }

        cGate *ethOutGate = gate("eth$o");
        if (!ethOutGate->isPathOK()) {
            EV << "dropping frame. " << getParentModule()->getFullName() << " is not connected. " << endl;
            scheduleAt(simTime(), this->endServiceMsg); // drop the message, try to get an other frame
            delete msg;
            return;
        }

        auto *drChan = check_and_cast<cDatarateChannel*>(ethOutGate->getTransmissionChannel());
        if (drChan->isBusy()) {
            throw cRuntimeError("MAC[%s] tries to send on channel[%s] when the line is busy.", this->getName(), drChan->getName());
        }

        if (drChan->isDisabled()) {
            delete msg;
            scheduleAt(simTime(), endServiceMsg); // drop the message, try to get an other frame
            EV << "Dropping frame: channel is disabled. " << endl;
            
            return;
        }

        // Encapsulation
        cPacket *cpkt = check_and_cast<cPacket*>(msg);
        cpkt->addByteLength(7 + 1);  // increase length with (PREAMBLE + SFD)

        if (enforceSwitchMaxDelay) {
            auto *frame = check_and_cast<afdx::AFDXMessage *>(msg);

            if (!frame->getHasSwitchIngressTime()) {
                throw cRuntimeError("Frame has no switch ingress timestamp");
            }

            // The frame includes the preamble and SFD at this point.
            // Estimate when its last bit will leave this output port.
            // The channel gives transmission duration in simulation time.
            simtime_t transmissionFinish =
                simTime() + drChan->calculateDuration(frame);

            // Predict the switch clock's reading when the last bit leaves.
            inet::clocktime_t finishClockTime =
                clock->computeClockTimeFromSimTime(transmissionFinish);

            // Both readings come from this switch's local clock.
            inet::clocktime_t switchAge =
                finishClockTime - frame->getSwitchIngressClockTime();

            if (switchAge > maxFrameAge) {
                EV_INFO << "Dropping frame: predicted switch age "
                        << switchAge << " exceeds " << maxFrameAge << endl;

                delete msg;
                scheduleAt(simTime(), endServiceMsg);
                return;
            }
        }

        timestampPtpSync(msg);
        timestampPtpDelayReq(msg);

        // Record the corrected local clock at actual transmission start.
        // Use plane A, consistently with the existing latency statistics.
        if (0 == strcmp(getName(), "macA")) {
            const auto *frame = check_and_cast<AFDXMessage *>(msg);

            NetworkStatistics::get(this)->recordPhyStartLocalTime(frame->getVirtualLinkId(), clock->getClockTime().dbl());
        }

        send(msg, ethOutGate);

        // calculate inter-frame gap (12byte) and add it to the processing time
        simtime_t IFG_TIME = 12 * 8 / drChan->getDatarate();
        scheduleAt(drChan->getTransmissionFinishTime() + IFG_TIME, endServiceMsg);

        /* The MAC in in two modules: EndSystem and SwitchPort
            - In EndSytem: it is named macA and macB 
            - In SwitchPort: it is named mac 
        */
        auto *afdxMessage = check_and_cast<afdx::AFDXMessage *>(msg);
        if (0 == strcmp(getName(), "macA")) {
            /* EndSystem only */
            /* Get the timings from only connection A */

            /* simulation time */
            simtime_t estotalLat = simTime() - afdxMessage->getCreationTime();

            // BAG latency is not included in scheduling latency, it is measured separately.
            // scheduling latency is the time difference between EndSystem output and RegulatorLogic output
            simtime_t schedLatency = simTime() - afdxMessage->getRegLogExitTime();
            NetworkStatistics::get(this)->recordEndSystemLatency(
                afdxMessage->getVirtualLinkId(), estotalLat, schedLatency);
        }

        return;
    }

    void MAC::handleReceptionStart(cMessage *msg)
    {
        auto *packet = check_and_cast<cPacket *>(msg);

        if (packet->isUpdate()) {
            throw cRuntimeError("MAC reception updates are not supported.");
        }

        const simtime_t remaining = packet->getRemainingDuration();
        if (remaining <= SIMTIME_ZERO) {
            throw cRuntimeError("Received packet must have a positive remaning duration.");
        }
        
        timestampPtpSyncReception(msg);
        timestampPtpDelayReqReception(msg);

        pendingReceptions.insert(msg);
        scheduleAt(simTime() + remaining, msg);
    }

    void MAC::timestampPtpSync(cMessage *msg)
    {
        if (!ptpTimestampingEnabled) {
            return;
        }

        auto *frame = check_and_cast<AFDXMessage *>(msg);
        if (frame->getEtherType() != 0x88F7) {
            return;
        }

        auto *sync = check_and_cast<PtpMessage*>(frame);
        if (sync->getPtpMessageType() != PTP_SYNC) {
            return;
        }

        const int localEsId = getParentModule()->getIndex();
        if (localEsId < 0 || sync->getMasterId() != localEsId) {
            throw cRuntimeError("Sync transmission timestamp must occur at the master Ensystems output MAC");
        }

        if (sync->getHasT1()) {
            throw cRuntimeError("Syncalready has tt1 before origination MAC transmission.");
        }

        const auto txClockTime = clock->getClockTime();
        const uint32_t ticks = afdx::ptp::encodeTimestamp(txClockTime);

        sync->setT1Ticks(ticks);
        sync->setHasT1(true);

        EV_INFO << "PTP Sync TX: ES=" << localEsId
            << ", MAC=" << getName()
            << ", interface=" << sync->getInterfaceId()
            << ", round=" << sync->getRoundId()
            << ", simulationTime=" << simTime()
            << ", clockTime=" << txClockTime
            << ", t1Ticks=" << ticks
            << "\n";
    }

    void MAC::timestampPtpSyncReception(cMessage *msg)
    {
        if (!ptpTimestampingEnabled) {
            return;
        }

        auto *frame = check_and_cast<AFDXMessage *>(msg);
        if (frame ->getEtherType() != 0x88F7) {
            return;
        }

        auto *sync = check_and_cast<PtpMessage *>(msg);
        if (sync->getPtpMessageType() != PTP_SYNC) {
            return;
        }

        const int localEsId = getParentModule()->getIndex();
        if (localEsId < 0) {
            throw cRuntimeError("PTP reception timestamping requires an indexed EndSystem.");
        }

            // A Sync returned to its origin is not a slave measurement.
        if (localEsId == sync->getMasterId()) {
            throw cRuntimeError("Master should be the one sending SYNC messages, not receiving.");
        }

        const auto rxClockTime = clock->getClockTime();
        const uint32_t ticks = afdx::ptp::encodeTimestamp(rxClockTime);

        sync->setRxTimestampTicks(ticks);
        sync->setHasRxTimestamp(true);
        sync->setRxInterfaceId(ptpInterfaceId);

        auto *ptpModule = check_and_cast<Ptp *>(getParentModule()->getSubmodule("ptp"));
        sync->setRxClockGeneration(ptpModule->getClockGeneration());

        EV_INFO << "PTP Sync RX start: ES=" << localEsId
            << ", MAC=" << getName()
            << ", interface=" << ptpInterfaceId
            << ", round=" << sync->getRoundId()
            << ", simulationTime=" << simTime()
            << ", clockTime=" << rxClockTime
            << ", t1Ticks=" << sync->getT1Ticks()
            << ", t2Ticks=" << ticks
            << "\n";
    }

    void MAC::timestampPtpDelayReq(cMessage *msg)
    {
        if (!ptpTimestampingEnabled) {
            return;
        }

        auto *frame = check_and_cast<AFDXMessage *>(msg);

        if (frame->getEtherType() != 0x88F7)
            return;

        auto *request = check_and_cast<PtpMessage *>(frame);
        if (request->getPtpMessageType() != PTP_DELAY_REQ)
            return;

        const int localEsId = getParentModule()->getIndex();
        if (localEsId < 0 ||
            request->getSenderId() != localEsId ||
            request->getMasterId() < 0 ||
            request->getMasterId() == localEsId) {
            throw cRuntimeError("DelayReq timestamping must occur at the originating slave MAC.");
        }

        if (ptpInterfaceId != 1 && ptpInterfaceId != 2) {
            throw cRuntimeError("Invalid local interface for DelayReq timestamping.");
        }

        if (request->getInterfaceId() != ptpInterfaceId) {
            throw cRuntimeError("DelayReq transmit interface does not match the local MAC interface.");
        }

        const auto txClockTime = clock->getClockTime();
        const uint32_t ticks = afdx::ptp::encodeTimestamp(txClockTime);

        auto *ptpModule = check_and_cast<Ptp *>(getParentModule()->getSubmodule("ptp"));
        ptpModule->recordDelayReqTx(request->getRoundId(), ptpInterfaceId, ticks);

        EV_INFO << "PTP DelayReq TX: ES=" << localEsId
                << ", MAC=" << getName()
                << ", interface=" << ptpInterfaceId
                << ", round=" << request->getRoundId()
                << ", simulationTime=" << simTime()
                << ", clockTime=" << txClockTime
                << ", t3Ticks=" << ticks
                << "\n";
    }

    void MAC::timestampPtpDelayReqReception(cMessage *msg)
    {
        if (!ptpTimestampingEnabled) {
            return;
        }

        auto *frame = check_and_cast<AFDXMessage *>(msg);
        if (frame->getEtherType() != 0x88F7) {
            return;
        }

        auto *request = check_and_cast<PtpMessage *>(frame);
        if (request->getPtpMessageType() != PTP_DELAY_REQ) {
            return;
        }

        const int localEsId = getParentModule()->getIndex();
        if (localEsId < 0 ||
            request->getMasterId() != localEsId ||
            request->getSenderId() < 0 ||
            request->getSenderId() == localEsId) {
            throw cRuntimeError("DelayReq reception timestamping must occur at the destination master MAC.");
        }

        if (ptpInterfaceId != 1 && ptpInterfaceId != 2) {
            throw cRuntimeError( "Invalid local interface for DelayReq reception.");
        }

        // Your topology connects plane A to A and plane B to B.
        if (request->getInterfaceId() != ptpInterfaceId) {
            throw cRuntimeError("DelayReq transmit and receive planes do not match.");
        }

        const auto rxClockTime = clock->getClockTime();
        const uint32_t ticks = afdx::ptp::encodeTimestamp(rxClockTime);

        // Preserve the first-bit timestamp in this packet too.
        request->setRxTimestampTicks(ticks);
        request->setRxInterfaceId(ptpInterfaceId);
        request->setHasRxTimestamp(true);

        auto *ptpModule = check_and_cast<Ptp *>(getParentModule()->getSubmodule("ptp"));
        ptpModule->recordDelayReqRx(request->getRoundId(), request->getSenderId(), ptpInterfaceId, ticks);

        EV_INFO << "PTP DelayReq RX start: master=" << localEsId
                << ", slave=" << request->getSenderId()
                << ", MAC=" << getName()
                << ", interface=" << ptpInterfaceId
                << ", round=" << request->getRoundId()
                << ", simulationTime=" << simTime()
                << ", clockTime=" << rxClockTime
                << ", t4Ticks=" << ticks
                << "\n";
    }


} // namespace afdx
