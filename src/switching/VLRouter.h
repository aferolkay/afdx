//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#ifndef __VLROUTER_H__
#define __VLROUTER_H__

#include <map>
#include "AFDXDefs.h"
#include "messages/AFDXMessage_m.h"

namespace afdx {

    class VLRouter : public cSimpleModule
    {
        using VirtualLinkPorts = std::multimap<int, int>;
        
        protected:
            virtual void initialize();
            virtual void handleMessage(cMessage *msg);
            
        private:
            void readVirtualLinkPortMapping(const std::string file);
            void routePacket(AFDXMessage *afdxMessage);
            
        private:
            std::string configTableName;
            VirtualLinkPorts vlToOutPortMappings;
    };

}; // namespace afdx

#endif
