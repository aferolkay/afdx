//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
#include "regulation/RegulatorLogic.h"

#include "inet/clock/common/ClockEvent_m.h"
#include "inet/clock/contract/ClockTime.h"
#include "messages/AFDXMessage_m.h"
#include "omnetpp/checkandcast.h"
#include "omnetpp/csimulation.h"
#include "omnetpp/simtime_t.h"

namespace afdx {

    Define_Module(RegulatorLogic);

    RegulatorLogic::~RegulatorLogic() 
    {
        for (auto& [vlId, state]: vlStates) {
            auto timer = state.bagTimer; 
            if (timer != nullptr && timer->getClock() != nullptr) {
                clock->cancelClockEvent(timer);
            }

            cancelAndDelete(timer);

            auto& frames = state.pendingFrames;
            while (!frames.empty()) {
                auto message = frames.front();
                delete message;
                frames.pop();
            }
        }
    }

    void RegulatorLogic::initialize()
    {
        maxFramesStored = par("maxVLIDQueueSize");

        clock = inet::getModuleFromPar<inet::IClock>(par("clockModule"), this);

        bagRegulationEnabled = par("bagRegulationEnabled").boolValue();
    }

    void RegulatorLogic::handleMessage(cMessage *msg)
    {
        if (msg->isSelfMessage()) {
            
            handleBagNotifier(msg);

            return;
        }

        handleIncomingFrame(msg);
    }

    void RegulatorLogic::handleBagNotifier(cMessage *msg)
    {
        const auto selfMessage = msg;
        const int vlId = selfMessage->getKind();
        auto &state = vlStates[vlId];

        if (state.pendingFrames.empty()) {
            /* nothing to send */
            auto trash = state.bagTimer; 
            state.bagTimer = nullptr;
            delete trash; 

            return;
        } 

        auto frame = state.pendingFrames.front();
        state.pendingFrames.pop();
        
        /* rearrange the notifier */
        auto afdxMessage = check_and_cast<AFDXMessage*>(frame);
        const double bag = afdxMessage->getBagValue();
        clock->scheduleClockEventAfter(inet::clocktime_t(bag), check_and_cast<inet::ClockEvent *>(selfMessage));
        
        send(frame, "out");
        
        return;
    }

    void RegulatorLogic::handleIncomingFrame(cMessage *msg)
    {
        auto afdxMessage = check_and_cast<AFDXMessage*>(msg);
        
        afdxMessage->setRegLogEntryTime(simTime());

        if (!bagRegulationEnabled) {
            send(msg, "out");
            return;
        }

        const int vlId = afdxMessage->getVirtualLinkId();
        const double bag = afdxMessage->getBagValue();

        auto stateIterator = vlStates.find(vlId);
        const bool entryFound = stateIterator != vlStates.end();
        const bool onCooldown = entryFound && (stateIterator->second.bagTimer != nullptr) ;
        
        if (onCooldown) {
            /* queue the message to send later */
            auto& queue = stateIterator->second.pendingFrames;
            if (queue.size() >= static_cast<size_t>(maxFramesStored)) {
                throw cRuntimeError("Max queue size(%d)) reached for VL#%d", maxFramesStored, vlId);
            }

            queue.push(msg);

            return;
        }
        
        /* send the frame */
        send(msg, "out");
        
        /* start bag timer */
        auto& state = vlStates[vlId];

        inet::ClockEvent *bagNotifier = new inet::ClockEvent("bag_notifier");
        bagNotifier->setKind(vlId);
        state.bagTimer = bagNotifier;
        clock->scheduleClockEventAfter(inet::clocktime_t(bag), bagNotifier);
        
        return;
    }
}; // namespace afdx

