#include "source/Source_ext.h"

#include <algorithm>

#include "inet/clock/common/ClockTime.h"
#include "inet/clock/base/ClockBase.h"
#include "inet/clock/contract/ClockTime.h"
#include "messages/SubsystemMessage_m.h"
#include "omnetpp/cexception.h"
#include "omnetpp/csimplemodule.h"
#include "omnetpp/simtime_t.h"
#include "statistics/NetworkStatistics.h"

namespace afdx {

    Define_Module(Source_ext);

    Source_ext::~Source_ext()
    {
        if (generationTimer != nullptr) {
            // During teardown, the clock may already have been destroyed.
            if (generationTimer->getClock() != nullptr)
                clock->cancelClockEvent(generationTimer);

            cancelAndDelete(generationTimer);
        }
    }

    void Source_ext::initialize(int stage)
    {
        if (stage == inet::INITSTAGE_LOCAL) {
            SourceBase::initialize();

            startTime = par("startTime");
            stopTime = par("stopTime");
            numJobs = par("numJobs");
            baudrate = par("baudrate");

            clock = inet::getModuleFromPar<inet::IClock>(par("clockModule"), this);
        }
        else if (stage == inet::INITSTAGE_APPLICATION_LAYER) {
            generationTimer = new inet::ClockEvent("newJobTimer");

            if (timeSyncAware) {
                /* necessary to eliminate packets burst that may arise in generated in [oldClock,newClock] */
                generationTimer->setOverdueClockEventHandlingMode(inet::EXECUTE);
                
                check_and_cast<omnetpp::cComponent *>(clock)->subscribe(inet::ClockBase::timeChangedSignal, this);
            }
            
            if (startTime < clock->getClockTime()) {
                throw cRuntimeError("Initial clock time can't be larger than any VL's offset.");
            }
            clock->scheduleClockEventAt(startTime, generationTimer);
        }
    }

    void Source_ext::handleMessage(cMessage *msg)
    {
        ASSERT(msg == generationTimer); 

        const bool numJobsValid = (numJobs < 0) || (numJobs > jobCounter);
        const bool clockTimeValid = (stopTime < 0) || (stopTime > clock->getClockTime());
        if ((numJobsValid == false) || (clockTimeValid == false)) {
            /* kill the source */
            delete generationTimer;
            generationTimer = nullptr;

            return;
        }
        
        inet::clocktime_t interval = par("interArrivalTime"); 
        if (interval <= 0) throw cRuntimeError("interArrivalTime must be positive.");

        if (!timeSyncAware) {
            /* message generation interArrivalTime is independent of time syncronization */
            clock->scheduleClockEventAfter(interval, generationTimer);
        } else {
            const inet::clocktime_t now = clock->getClockTime();
            const auto nextGeneration = nextGenerationTime(now, interval);
        
            clock->scheduleClockEventAt(nextGeneration, generationTimer);
        }

        if (baudrate == 0) {
            SendOptions opts;
            opts.duration(SIMTIME_ZERO);
            send(createJob(), opts, "out");
        
            return;
        }

        send(createJob(), "out");
        
        return;
    }

    Job* Source_ext::createJob()
    {
        SubsystemMessage *msg = new SubsystemMessage();
        msg->setPriority(par("jobPriority").intValue());
        msg->setPacketLength(par("packetLength").intValue());
        msg->setPartitionId(par("partitionId").intValue());
        
        // Each source connects to the marshaller with the same array index.
        auto *marshaller = getParentModule()->getSubmodule("afdxMarshall", getIndex());
        const int vl = marshaller->par("virtualLinkId").intValue();
        NetworkStatistics::get(this)->recordSourceLocalTime(vl, clock->getClockTime().dbl());
        
        this->jobCounter++;
        return msg;
    }

    void Source_ext::receiveSignal(omnetpp::cComponent *source,
                       omnetpp::simsignal_t signal,
                       const omnetpp::SimTime& value,
                       omnetpp::cObject *details) 
    {
        Enter_Method_Silent();

        if (!timeSyncAware) {
            return;
        }

        if (signal != inet::ClockBase::timeChangedSignal)
        {
            return;
        }

        if (generationTimer == nullptr)
        {
            return;
        }

        /* A pending timer is still registered with the clock.
         * A skipped timer has been detached but has not been deleted.
         */
         if (generationTimer->getClock() != nullptr) {
            return;
        }

        const inet::clocktime_t interval = par("interArrivalTime");
        if (interval <= 0) throw cRuntimeError("interArrivalTime must be positive.");

        const auto next = nextGenerationTime(clock->getClockTime(), interval);

        clock->scheduleClockEventAt(next, generationTimer);
    }

    inet::clocktime_t Source_ext::nextGenerationTime(inet::clocktime_t now, inet::clocktime_t interArrivalTime) 
    {   
        if (now < startTime) {
            return startTime;
        }

        /* offset + k * BAG */
        const auto periodRaw = interArrivalTime.raw();
        const auto elapsedRaw = (now - startTime).raw();
        const auto remainingRaw = periodRaw - (elapsedRaw % periodRaw);

        return now + inet::ClockTime::fromRaw(remainingRaw);
    }
}; // namespace afdx

