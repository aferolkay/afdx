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

namespace afdx {

    class TrafficPolicy : public cSimpleModule
    {
        protected:
            virtual void initialize();
            virtual void handleMessage(cMessage *msg);
    
        private:
            struct TokenBucketState {
                double credit;
                double lastHit;
            };
            using VirtualLinkId = int;
            
            std::map<VirtualLinkId, TokenBucketState> tokenBuckets;
            double minJitter;
            int bandwidthMbps;
    };

}; // namespace afdx

#endif
