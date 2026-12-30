#include "ClockRecorder.h"

#include "inet/clock/base/ClockBase.h"
#include "inet/clock/model/SettableClock.h"
#include "inet/common/ModuleAccess.h"
#include "omnetpp/cexception.h"
#include "omnetpp/checkandcast.h"

namespace afdx {

    Define_Module(ClockRecorder);

    ClockRecorder::~ClockRecorder()
    {
        ready = false;
        unsubscribeAll();

        cancelAndDelete(sampleTimer);
    }

    void ClockRecorder::initialize(int stage)
    {
        if (stage != inet::INITSTAGE_LAST) {
            return;
        }

        if (!par("enabled").boolValue()) {
            return;
        }

        sampleInterval = par("sampleInterval");
        if(sampleInterval <= SIMTIME_ZERO) {
            throw omnetpp::cRuntimeError("Clock recorder sample interval must be positive");
        }

        clock = inet::getModuleFromPar<inet::SettableClock>(par("clockModule"), this);
        underlyingClock = clock->getUnderlyingClock();
        clockSource = omnetpp::check_and_cast<omnetpp::cComponent *>(clock);

        settableClockVector.setName("settableClockTime");
        settableClockVector.setUnit("s");

        underlyingClockVector.setName("underlyingClockTime");
        underlyingClockVector.setUnit("s");

        sampleTimer = new omnetpp::cMessage("clockRecorderSample");

        clockSource->subscribe(inet::ClockBase::timeChangedSignal, this);

        ready = true;

        recordClocks();
        scheduleAfter(sampleInterval, sampleTimer);
    }

    void ClockRecorder::handleMessage(omnetpp::cMessage *msg)
    {
        if (msg != sampleTimer) {
            throw omnetpp::cRuntimeError("ClockRecorder received an unexpected message.");
        }

        recordClocks();

        // Simulation-time sampling remains independent of clock steps.
        scheduleAfter(sampleInterval, sampleTimer);
    }

    void ClockRecorder::receiveSignal(omnetpp::cComponent *source,
                                      omnetpp::simsignal_t signal,
                                      const omnetpp::SimTime& value,
                                      omnetpp::cObject *details)
    {
        Enter_Method_Silent();

        if (!ready || source != clockSource || signal != inet::ClockBase::timeChangedSignal) {
            return;
        }

        recordClocks();
    }

    void ClockRecorder::recordClocks() {
        if (!ready) {
            return;
        }

        const auto settableTime = clock->getClockTime();
        const auto underlyingTime = underlyingClock->getClockTime();

        settableClockVector.record(settableTime.dbl());
        underlyingClockVector.record(underlyingTime.dbl());
    }

    void ClockRecorder::finish() 
    {
        if (ready){
            recordClocks();
        }

        ready = false;
    }


} // namespace afdx