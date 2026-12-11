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
#include "omnetpp/csimulation.h"
#include "omnetpp/simtime.h"
#include "messages/AFDXMessage_m.h"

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
        endSystemTotalLatencySignal = registerSignal("endSystemTotalLatency");
        endSystemSchedulingLatencySignal = registerSignal("endSystemSchedulingLatency");

        endServiceMsg = new cMessage("end-tx");
        reserved = false;
        selectionStrategy = queueing::SelectionStrategy::create(par("fetchingAlgorithm"), this, true);
        if (!selectionStrategy) {
            error("invalid selection strategy");
        }
        maxFrameAge = par("maxFrameAge");
        enforceSwitchMaxDelay = par("enforceSwitchMaxDelay");

        clock = inet::getModuleFromPar<inet::IClock>(par("clockModule"), this);
    }

    /*
    * As long as a real message is received, this function will work periodically.
    * It keeps schedule'in endServiseMsgs whether when an error occured or the message sent-out successfully.
    * If an error occurs, it schedules an endServiceMsg. And this action will request a message from a the queue(block next door) which leads to a trigger from port in
    * */
    void MAC::handleMessage(cMessage *msg)
    {
        const std::string blockName = (this->getParentModule()->getParentModule())->getName(); /* retrieve switch name  */
        
        if (msg == endServiceMsg) {
            handleFinishTransmit(msg);
            
            return;
        }
                
        // received on Ethernet in port
        if (msg->arrivedOn("eth$i")) {
            handleReceiveFrame(msg);

            return; // do not allow a fall-back because msg->arrivedOn("in") would return now true (we already sent out the message)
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
            scheduleAt(simTime(), this->endServiceMsg); // reschedule the message for now, try to get an other frame
            delete msg;
            return;
        }

        auto *drChan = check_and_cast<cDatarateChannel*>(ethOutGate->getTransmissionChannel());
        if (drChan->isBusy()) {
            throw cRuntimeError("MAC[%s] tries to send on channel[%s] when the line is busy.", this->getName(), drChan->getName());
        }

        if (drChan->isDisabled()) {
            delete msg;
            scheduleAt(simTime(), endServiceMsg); // reschedule the message for now, try to get an other frame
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

        send(msg, ethOutGate);

        // calculate inter-frame gap (12byte) and add it to the processing time
        simtime_t IFG_TIME = 12 * 8 / drChan->getDatarate();
        scheduleAt(drChan->getTransmissionFinishTime() + IFG_TIME, endServiceMsg);

        /* The MAC in in two modules: EndSystem and SwitchPort
            - In EndSytem: it is named macA and macB 
            - In SwitchPort: it is named mac 
        */
        auto *afdxMessage = check_and_cast<afdx::AFDXMessage *>(msg);
        const bool isEndSystemMac = 0 == strcmp(getName(), "macA") || 0 == strcmp(getName(), "macB");
        if (isEndSystemMac) {
            const bool linkAEnabled = getParentModule()->getSubmodule("redundancyController")
                    ->par("copyToLinkA").boolValue();
            const bool isPrimaryTransmission = afdxMessage->getInterfaceId() == 1
                    || (!linkAEnabled && afdxMessage->getInterfaceId() == 2);
            if (!isPrimaryTransmission) {
                return;
            }

            const simtime_t endSystemTotalLatency = simTime() - afdxMessage->getCreationTime();
            emit(endSystemTotalLatencySignal, endSystemTotalLatency);

            // BAG latency is not included in scheduling latency, it is measured separately.
            // scheduling latency is the time difference between EndSystem output and RegulatorLogic output
            const simtime_t endSystemSchedulingLatency = simTime() - afdxMessage->getRegLogExitTime();
            emit(endSystemSchedulingLatencySignal, endSystemSchedulingLatency);
        }

        return;
    }

} // namespace afdx
