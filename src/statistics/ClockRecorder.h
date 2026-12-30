#ifndef AFDX_CLOCK_RECORDER_H
#define AFDX_CLOCK_RECORDER_H

#include <omnetpp.h>

#include "inet/clock/contract/IClock.h"
#include "inet/clock/model/SettableClock.h"
#include "inet/common/InitStages.h"
#include "omnetpp/ccomponent.h"
#include "omnetpp/clistener.h"
#include "omnetpp/cmessage.h"
#include "omnetpp/cobject.h"
#include "omnetpp/coutvector.h"
#include "omnetpp/csimplemodule.h"
#include "omnetpp/simtime_t.h"

namespace afdx {

    class ClockRecorder : public omnetpp::cSimpleModule, public omnetpp::cListener
    {
        public:
            ~ClockRecorder() override;

        protected:
            int numInitStages() const override
            {
                return inet::NUM_INIT_STAGES;
            }

            void initialize() override {};
            void initialize(int stage) override;

            void handleMessage(omnetpp::cMessage *msg) override;
            
            void finish(cComponent *component, omnetpp::simsignal_t signalID) override {};
            void finish() override;

            void receiveSignal(omnetpp::cComponent *source,
                               omnetpp::simsignal_t signal,
                               const omnetpp::SimTime& value,
                               omnetpp::cObject *details) override;
            
        private:
            void recordClocks();

            bool ready = false;

            omnetpp::simtime_t sampleInterval;
            omnetpp::cMessage *sampleTimer;

            inet::SettableClock *clock = nullptr;
            inet::IClock *underlyingClock = nullptr;

            omnetpp::cComponent *clockSource = nullptr;

            omnetpp::cOutVector settableClockVector;
            omnetpp::cOutVector underlyingClockVector;
    };    
} // namespace afdx

#endif