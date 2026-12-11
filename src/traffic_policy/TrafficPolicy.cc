//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

/*
 * TODO Byte-based/frame-based filtering selection can be added.
 * In this model byte-based is applied. ACi is decreased as received frame's size each, not Smax.
 * */
#include "TrafficPolicy.h"

#include "inet/clock/contract/IClock.h"
#include "inet/common/ModuleAccess.h"
#include "messages/AFDXMessage_m.h"

namespace afdx {

    Define_Module(TrafficPolicy);

    void TrafficPolicy::initialize()
    {
        droppedSignal = registerSignal("dropped");
        tokenCreditSignal = registerSignal("tokenCredit");

        bandwidthMbps = par("bandwidth").intValue(); /* Note: seems like it is unused. */
        minJitter = par("minJitter").doubleValue(); /* Note: seems like it is unused. */
        clock = inet::getModuleFromPar<inet::IClock>(par("clockModule"), this);
    }

    void TrafficPolicy::handleMessage(cMessage *msg)
    {
        const size_t phyOverhead_bit   = 20 * 8;
        const auto *afdxMessage     = check_and_cast<AFDXMessage*>(msg);
        const int vlId              = afdxMessage->getVirtualLinkId();
        const double rho_bps        = afdxMessage->getRho();
        const double sigma_bit      = afdxMessage->getSigma();
        const size_t frameSize_bit     = afdxMessage->getBitLength() + phyOverhead_bit;
        const auto moduleTime       = clock->getClockTime();
        
        if (tokenBuckets.find(vlId) == tokenBuckets.end()) {
            tokenBuckets[vlId] = {.credit = static_cast<double>(sigma_bit), .lastHit = moduleTime};
        }

        auto& tokenBucket = tokenBuckets[vlId];
        const auto timeDiff = moduleTime - tokenBucket.lastHit;
        const double accumulatedCredit_bit = timeDiff.dbl() * rho_bps;
        const double accumulatedTokenVolume = std::min(
            static_cast<double>(sigma_bit), 
            (tokenBucket.credit + accumulatedCredit_bit));
        
        tokenBucket.lastHit = moduleTime;
        tokenBucket.credit = accumulatedTokenVolume;

        emit(tokenCreditSignal, tokenBucket.credit);

        bool isTokenSufficient = tokenBucket.credit >= frameSize_bit;
        if (!isTokenSufficient) {
            EV_INFO << "Traffic policy dropped frame (VL=" << vlId
                    << ", available credit=" << tokenBucket.credit
                    << " bit, required=" << frameSize_bit << " bit)" << endl;
            emit(droppedSignal, 1L);
            delete msg;

            return;
        }
    
        tokenBucket.credit -= static_cast<double>(frameSize_bit);
        emit(tokenCreditSignal, tokenBucket.credit);
        
        send(msg, "out");
        
        return;
    }

}; // namespace afdx

