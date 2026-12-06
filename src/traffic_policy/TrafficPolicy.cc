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

#include "messages/AFDXMessage_m.h"
#include "omnetpp/simtime.h"
#include "statistics/NetworkStatistics.h"

namespace afdx {

    Define_Module(TrafficPolicy);

    void TrafficPolicy::initialize()
    {
        bandwidthMbps = par("bandwidth").intValue();
        minJitter = par("minJitter").doubleValue();
        minJitter /= 1000;
    }

    void TrafficPolicy::handleMessage(cMessage *msg)
    {
        const int phyOverhead_bit   = 20 * 8;
        auto *afdxMessage           = check_and_cast<AFDXMessage*>(msg);
        const int vlId              = afdxMessage->getVirtualLinkId();
        const int rho_bit           = afdxMessage->getRho(); // rho: mb/sec
        const int sigma_bit         = afdxMessage->getSigma();
        const int frameSize_bit     = afdxMessage->getBitLength() + phyOverhead_bit;
        
        bool record = false;
        NetworkStatistics::SwitchDefinition sw = NetworkStatistics::getInstance()->getSwitchDefinition(this);
        if (NetworkStatistics::getInstance()->isInSwitchAPort(sw)) {
            record = true;
        }
        
        if (tokenBuckets.find(vlId) == tokenBuckets.end()) {
            
            tokenBuckets[vlId] = {.credit = static_cast<double>(sigma_bit), .lastHit = simTime().dbl()};

        }

        auto& tokenBucket = tokenBuckets[vlId];
        /* TODO: take timediff and recordings according to the free running clock */
        const double timeDiff_s = simTime().dbl() - tokenBucket.lastHit;
        const double accumulatedCredit_bit = timeDiff_s * rho_bit;
        const double accumulatedTokenVolume = std::min(
            static_cast<double>(sigma_bit), 
            (tokenBucket.credit + accumulatedCredit_bit));
        
        tokenBucket.lastHit = simTime().dbl();
        tokenBucket.credit = accumulatedTokenVolume;

        if (record) {
            NetworkStatistics::getInstance()->record(
                CREDIT_PER_VL_PER_SW, 
                afdxMessage->getVirtualLinkId(),
                tokenBucket.credit, 
                sw.index);
        }

        bool isTokenSufficient = tokenBucket.credit >= frameSize_bit;
        if (!isTokenSufficient) {
            isTokenSufficient = false;
            int diff = tokenBucket.credit - frameSize_bit;
            if (record) {
                
                NetworkStatistics::getInstance()->record(
                    CREDIT_PER_VL_PER_SW, 
                    afdxMessage->getVirtualLinkId(), 
                    diff,
                    sw.index);
                
                NetworkStatistics::getInstance()->record(
                    CREDIT_PER_VL_PER_SW, 
                    afdxMessage->getVirtualLinkId(),
                    tokenBucket.credit, 
                    sw.index);

                NetworkStatistics::getInstance()->record(
                    DROPPED_FRAMES_TRAFFIC_POLICY_PER_VL,
                    afdxMessage->getVirtualLinkId(), 
                    sw.index);

                std::cout << "TOKEN_INSUFFICIENT (VL:" << vlId << ") SW:" << sw.index << endl;
            }

            delete msg;

            return;
        }
    
        tokenBucket.credit -= static_cast<double>(frameSize_bit);
            
        if (record) {
            NetworkStatistics::getInstance()->record(
                CREDIT_PER_VL_PER_SW, 
                afdxMessage->getVirtualLinkId(),
                tokenBucket.credit,
                sw.index);
        }
        
        send(msg, "out");
        
        return;
    }

}; // namespace afdx

