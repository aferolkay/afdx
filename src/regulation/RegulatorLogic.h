//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#ifndef __REGULATORLOGIC_H__
#define __REGULATORLOGIC_H__

#include <map>
#include <queue>

#include "AFDXDefs.h"
#include "inet/clock/contract/ClockEvent.h"
#include "messages/AFDXMessage_m.h"

#include "inet/clock/contract/IClock.h"
#include "inet/clock/common/ClockEvent.h"
#include "inet/common/ModuleAccess.h"

namespace afdx {

    class RegulatorLogic : public cSimpleModule
    {
        public:
            ~RegulatorLogic() override;

        protected:
            void initialize() override;
            void handleMessage(cMessage *msg) override;

        private:
            void handleBagNotifier(cMessage *msg);
            void handleIncomingFrame(cMessage *msg);

            struct VirtualLinkState {
                std::queue<cMessage *> pendingFrames;
                inet::ClockEvent *bagTimer = nullptr;
            };
            using VirtualLinkId = int;

            std::map<VirtualLinkId, VirtualLinkState> vlStates;
            inet::IClock *clock = nullptr; /* parent module's free running clock */
            int maxFramesStored; 
            bool bagRegulationEnabled = true;
    };

}; // namespace afdx

#endif
