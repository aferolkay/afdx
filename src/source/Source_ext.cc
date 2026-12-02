#include "source/Source_ext.h"

#include <algorithm>

#include "messages/SubsystemMessage_m.h"
#include "omnetpp/csimplemodule.h"
#include "omnetpp/simtime_t.h"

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

            clock = inet::getModuleFromPar<inet::IClock>(
                par("clockModule"), this);
        }
        else if (stage == inet::INITSTAGE_APPLICATION_LAYER) {
            generationTimer = new inet::ClockEvent("newJobTimer");

            // If startTime has already passed, start immediately.
            auto firstTime = std::max(startTime, clock->getClockTime());
            clock->scheduleClockEventAt(firstTime, generationTimer);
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
        
        inet::clocktime_t interval = par("interArrivalTime"); // TODO: do we have to retrieve it each time?
        if (interval <= 0) {
            throw cRuntimeError("interArriveTime must be positive.");
        }

        clock->scheduleClockEventAfter(interval, generationTimer);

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
        this->jobCounter++;

        return msg;
    }
}; // namespace afdx

