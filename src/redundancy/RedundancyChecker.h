//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#ifndef __REDUNDANCYCHECKER_H__
#define __REDUNDANCYCHECKER_H__

#include "AFDXDefs.h"

#include <map>

#include "inet/clock/contract/IClock.h"
#include "inet/common/ModuleAccess.h"

namespace afdx {

    class RedundancyChecker : public cSimpleModule
    {
        protected:
            virtual void initialize();
            virtual void handleMessage(cMessage *msg);

        private:
            bool isEnabled;
            
            inet::IClock *freeRunningClock = nullptr; /* parent module's free running clock */
            inet::clocktime_t skewMax;

            struct PreviousFrame {
                inet::clocktime_t arrival = {};
                int sequenceNumber = -1;
            };

            std::map<int, PreviousFrame> previousFramesPerVL;
    };

}; // namespace afdx

#endif
