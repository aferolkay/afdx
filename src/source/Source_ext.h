//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#ifndef __MESSAGESOURCE_H__
#define __MESSAGESOURCE_H__

#include "Source.h"
#include "inet/clock/contract/IClock.h"
#include "inet/clock/common/ClockEvent.h"
#include "inet/common/InitStages.h"
#include "inet/common/ModuleAccess.h"

using namespace queueing;
namespace afdx {
    class Source_ext : public SourceBase, public omnetpp::cListener
    {
        public:
            ~Source_ext() override;

        protected:    
            int numInitStages() const override { return inet::NUM_INIT_STAGES; }
            void initialize() override { } /* Note: to silent the warning, no functionality. */
            void initialize(int stage) override;
            void handleMessage(cMessage *msg) override;
            Job *createJob() override;

            void receiveSignal(omnetpp::cComponent *source,
                               omnetpp::simsignal_t signal,
                               const omnetpp::SimTime& value,
                               omnetpp::cObject *details) override;
        
        private:
            inet::clocktime_t nextGenerationTime(inet::clocktime_t now, inet::clocktime_t interArrivalTime);
        
        private:
            inet::IClock *clock = nullptr; /* parent module's free running clock */
            inet::ClockEvent *generationTimer = nullptr;

            inet::clocktime_t startTime;
            inet::clocktime_t stopTime;
            
            int numJobs;
            double baudrate;
            bool timeSyncAware = true;

    };
}; // namespace afdx

#endif
