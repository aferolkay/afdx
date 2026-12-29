//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
//

#ifndef __MAC_H__
#define __MAC_H__

#include <set>

#include "IServer.h"
#include "SelectionStrategies.h"

#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/contract/IClock.h"

namespace afdx {
    /**
    * A full duplex Ethernet MAC module
    */
    class MAC : public cSimpleModule, public queueing::IServer
    {
        public:
            MAC();
            virtual ~MAC();
            virtual bool isIdle();
            virtual void allocate();
        
        protected:
            virtual void initialize();
            virtual void handleMessage(cMessage *msg); 

        private:
            void lock();
            void unlock();
            void handleFinishTransmit(cMessage *msg);
            void handleReceiveFrame(cMessage *msg);
            void handleTransmitFrame(cMessage *msg);
            void handleReceptionStart(cMessage *msg);
            
            void timestampPtpSync(cMessage *msg);
            void timestampPtpSyncReception(cMessage *msg);
            void timestampPtpDelayReq(cMessage *msg);
            void timestampPtpDelayReqReception(cMessage *msg);

        private:
            queueing::SelectionStrategy *selectionStrategy;
            bool reserved;
            cMessage *endServiceMsg;
            bool enforceSwitchMaxDelay = false;
            bool ptpTimestampingEnabled = false;
            int ptpInterfaceId = -1;

            // Frames waiting for their last bit to arrive.
            std::set<omnetpp::cMessage *> pendingReceptions;

            inet::clocktime_t maxFrameAge;
            inet::IClock *clock; /* parent module's free running clock */
    };
}; // namespace afdx

#endif
