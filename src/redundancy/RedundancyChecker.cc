//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#include "RedundancyChecker.h"
#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/model/SettableClock.h"
#include "messages/AFDXMessage_m.h"

namespace afdx {

    Define_Module(RedundancyChecker);

    void RedundancyChecker::initialize()
    {
        isEnabled = par("enabled");
        skewMax = par("skewMax");

        auto *settableClock = inet::getModuleFromPar<inet::SettableClock>(par("clockModule"), this);
        freeRunningClock = settableClock->getUnderlyingClock();
    }

    void RedundancyChecker::handleMessage(cMessage *msg)
    {
        if (!isEnabled) {
            /* pass through all received frames */ 
            send(msg, "out");

            return;
        }
        
        const auto arrivalTime = freeRunningClock->getClockTime();
        AFDXMessage* afdxMessage = check_and_cast<AFDXMessage*>(msg);
        const int vlId = afdxMessage->getVirtualLinkId();
        const int sequenceNumber = afdxMessage->getSeqNum();

        auto iter = previousFramesPerVL.find(vlId);
        if (iter == previousFramesPerVL.end()) {
            /* first frame, create entry */
            previousFramesPerVL[vlId] = {};
        }

        auto& lastArrivalTime = previousFramesPerVL[vlId].arrival;
        auto& prevSequenceNumber = previousFramesPerVL[vlId].sequenceNumber;
        
        for (;;) {

            if (sequenceNumber != prevSequenceNumber) {
                break;
            }

            const auto skew = arrivalTime - lastArrivalTime; 
            if (skew > skewMax) {
                break;
            }

            /* drop if the message is a duplication of the previous */
            delete afdxMessage;
            afdxMessage = nullptr;

            break;
        }
        
        if (afdxMessage) {
            send(afdxMessage, "out");
        }
         
        lastArrivalTime = arrivalTime;
        prevSequenceNumber = sequenceNumber;
    }

} // namespace afdx



