//
// This file is part of an OMNeT++/OMNEST simulation example.
//
// Copyright (C) 2006-2015 OpenSim Ltd.
//
// This file is distributed WITHOUT ANY WARRANTY. See the file
// `license' for details on this and other legal matters.
//

#include "PassiveQueue.h"
#include "Job.h"
#include "IServer.h"

#include "messages/AFDXMessage_m.h"

namespace afdx {
    Define_Module(PassiveQueue);

    PassiveQueue::~PassiveQueue()
    {
        delete selectionStrategy;
    }

    int PassiveQueue::length()
    {
        return queue.getLength();
    }

    void PassiveQueue::request(int gateIndex)
    {
        Enter_Method("request()!");
        ASSERT(!queue.isEmpty());
        Job *job;

        if (fifo) {
            job = (Job*) queue.pop();
        }
        else {
            job = (Job*) queue.back();
            queue.remove(job); // FIXME this may have bad performance as remove uses linear search
        }

        if (belongsSwitchPortA) {
            /* TODO: set from the free running clock. */
            simtime_t d = simTime() - job->getTimestamp();
            job->setTotalQueueingTime(job->getTotalQueueingTime() + d);
            AFDXMessage *afdxMsg = check_and_cast<AFDXMessage*>(job);
            double queueingTime = job->getTotalQueueingTime().dbl();

            recorder->record(SWITCH_QUEUEING_TIME_PER_VL_PER_SW, afdxMsg->getVirtualLinkId(), queueingTime, parentSwitchQuery.index);
            recorder->record(SWITCH_QUEUEING_TIME_PER_SWITCH, parentSwitchQuery, queueingTime);
            recorder->record(SWITCH_QUEUEING_TIME_PER_SW_PER_PORT, parentSwitchQuery, queueingTime, switchPortIndex);
            recorder->takeRecordAndCreateIfNotExist(
                SWITCH_QUEUEING_TIME_PER_SW_PER_VL_PER_PORT, 
                parentSwitchQuery, 
                afdxMsg->getVirtualLinkId(), 
                queueingTime,
                switchPortIndex);
            const int qLen = recorder->getQueueLengthCountInBit(parentSwitchQuery);
            recorder->record(SWITCH_QUEUE_LENGTH_PER_SWITCH, parentSwitchQuery, qLen);
            recorder->record(SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, parentSwitchQuery, qLen, switchPortIndex);
            recorder->decreaseQueueLengthCountInBit(parentSwitchQuery, afdxMsg->getBitLength());
            recorder->record(SWITCH_QUEUE_LENGTH_PER_SWITCH, parentSwitchQuery, qLen);
            recorder->record(SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, parentSwitchQuery, qLen, switchPortIndex);
        }
 
        sendJob(job, gateIndex);
    }

    void PassiveQueue::initialize()
    {
        fifo = par("fifo");
        capacity = par("capacity");
        queue.setName("queue");
        selectionStrategy = SelectionStrategy::create(par("sendingAlgorithm"), this, false);
        if (!selectionStrategy) {
            throw cRuntimeError("invalid selection strategy");
        }

        parentSwitchQuery = recorder->getSwitchDefinition(this);
        switchPortIndex = parentSwitchQuery.isInPort ? this->getParentModule()->getIndex() : -1; 
        /* if the module is contained in a switch, and its type is switchA, and is contained in a SwitchPort */
        belongsSwitchPortA = (parentSwitchQuery.index != -1) && (parentSwitchQuery.isA) && (parentSwitchQuery.isInPort);
        
        if (belongsSwitchPortA) {
            recorder->createRecorder(SWITCH_QUEUE_LENGTH_PER_SWITCH, parentSwitchQuery);
            recorder->createQueueLengthCounterInBit(parentSwitchQuery);
            recorder->createRecorder(SWITCH_QUEUEING_TIME_PER_SWITCH, parentSwitchQuery);
            recorder->createRecorder(SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, parentSwitchQuery, switchPortIndex);
            recorder->createRecorder(SWITCH_QUEUEING_TIME_PER_SW_PER_PORT, parentSwitchQuery, switchPortIndex);
        }
    }

    void PassiveQueue::handleMessage(cMessage *msg)
    {
        auto *job = check_and_cast<Job*>(msg); 
        auto *afdxMessage = check_and_cast<AFDXMessage*>(msg);

        // check for container capacity
        if (capacity >= 0 && queue.getLength() >= capacity) {
            EV << "Queue full! Job dropped.\n";
            if (hasGUI()) {
                bubble("Dropped!");
            }

            if (belongsSwitchPortA) {
                recorder->record(DROPPED_FRAMES_IN_QUEUE_PER_VL, afdxMessage->getVirtualLinkId(), this->getIndex());
            }

            delete msg;
            return;
        }

        /* TODO: set from the free running clock. */
        if (belongsSwitchPortA) {
            job->setTimestamp();
        }
    
        int gateId = selectionStrategy->select();
        if (gateId < 0) { 
            /* enqueue if no idle server found */
            queue.insert(job);
            
            if (belongsSwitchPortA) {
                int qLen = recorder->getQueueLengthCountInBit(parentSwitchQuery);
                recorder->record(SWITCH_QUEUE_LENGTH_PER_SWITCH, parentSwitchQuery, qLen);
                recorder->record(SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, parentSwitchQuery, qLen, switchPortIndex);
                recorder->increaseQueueLengthCountInBit(parentSwitchQuery, afdxMessage->getBitLength());
                qLen = recorder->getQueueLengthCountInBit(parentSwitchQuery);
                recorder->record(SWITCH_QUEUE_LENGTH_PER_SWITCH, parentSwitchQuery, qLen);
                recorder->record(SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, parentSwitchQuery, qLen, switchPortIndex);
            }

            return;
        }

        if (length()) {
            throw cRuntimeError("This should not happen. Queue is NOT empty and there is an IDLE server attached to us.");
        }
        
        /* send through without queueing */  
        sendJob(job, gateId);

        if (belongsSwitchPortA) {
            recorder->record(
                SWITCH_QUEUEING_TIME_PER_VL_PER_SW, 
                afdxMessage->getVirtualLinkId(), 
                0, 
                parentSwitchQuery.index);
            recorder->record(
                SWITCH_QUEUEING_TIME_PER_SWITCH, 
                parentSwitchQuery, 
                0);
            recorder->record(
                SWITCH_QUEUEING_TIME_PER_SW_PER_PORT, 
                parentSwitchQuery, 0, switchPortIndex);
            recorder->takeRecordAndCreateIfNotExist(
                SWITCH_QUEUEING_TIME_PER_SW_PER_VL_PER_PORT, 
                parentSwitchQuery, 
                afdxMessage->getVirtualLinkId(), 
                0, 
                switchPortIndex);
            int qLen = recorder->getQueueLengthCountInBit(parentSwitchQuery);
            recorder->record(
                SWITCH_QUEUE_LENGTH_PER_SWITCH, 
                parentSwitchQuery, 
                qLen);
            recorder->record(
                SWITCH_QUEUE_LENGTH_PER_SW_PER_PORT, 
                parentSwitchQuery, 
                qLen, 
                switchPortIndex);
        }
       
        return;
    }

    void PassiveQueue::refreshDisplay() const
    {
        // change the icon color
        getDisplayString().setTagArg("i", 1, queue.isEmpty() ? "" : "cyan");
    }

    void PassiveQueue::sendJob(Job *job, int gateIndex)
    {
        cGate *out = gate("out", gateIndex);
        send(job, out);
        check_and_cast<IServer*>(out->getPathEndGate()->getOwnerModule())->allocate();
    }

}; //namespace

