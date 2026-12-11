//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#ifndef __TRAFFICPOLICY_H__
#define __TRAFFICPOLICY_H__

#include <map>

#include "AFDXDefs.h"
#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/contract/IClock.h"

namespace afdx {

    class TrafficPolicy : public cSimpleModule
    {
        protected:
            virtual void initialize();
            virtual void handleMessage(cMessage *msg);
    
        private:
            simsignal_t droppedSignal;
            simsignal_t tokenCreditSignal;
            struct TokenBucketState {
                double credit;
                inet::clocktime_t lastHit;
            };
            using VirtualLinkId = int;
            
            std::map<VirtualLinkId, TokenBucketState> tokenBuckets;
            double minJitter; /* Note: seems like it is unused. */
            int bandwidthMbps; /* Note: seems like it is unused. */
            inet::IClock *clock; /* parent module's free running clock */
    };

}; // namespace afdx

#endif
