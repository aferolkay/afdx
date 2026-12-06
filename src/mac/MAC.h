//
// Copyright (C) 2013 OpenSim Ltd.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
//

#ifndef __MAC_H__
#define __MAC_H__

#include "IServer.h"
#include "SelectionStrategies.h"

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

        private:
            queueing::SelectionStrategy *selectionStrategy;
            bool reserved;
            simtime_t maxFrameAge;
            cMessage *endServiceMsg;
    };
}; // namespace afdx

#endif
