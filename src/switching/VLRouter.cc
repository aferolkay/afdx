//
// Copyright (C) 2013 OpenSim Ltd.
// Copyright (C) 2021 Emre Atik
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

/* In standard p.56, Switch Specification->Frame Filtering:
 * The frame path: whether the destination requested by the content
 *  of the Destination Address field (which in case of the AFDX is
 *  the Virtual Link Identifier) of the arriving frame is permitted or not
 *
 *  -> TODO If VL-ID is not found in the VL-table, it should be deleted.
 * */
#include "VLRouter.h"

#include <fstream>

namespace afdx {

    Define_Module(VLRouter);

    void VLRouter::initialize()
    {
        const std::string rawFileName = par("configTableName").str();
        
        configTableName = rawFileName.substr(1, rawFileName.size() - 2); /* crop first and last characters */
        readVirtualLinkPortMapping(configTableName);
    }

    void VLRouter::handleMessage(cMessage *msg)
    {
        AFDXMessage *afdx_msg = check_and_cast<AFDXMessage*>(msg);
        routePacket(afdx_msg);
        delete afdx_msg;
    }

    void VLRouter::readVirtualLinkPortMapping(const std::string file)
    {
        std::ifstream fileStream(file);

        if (!(fileStream.good())) {
            throw std::runtime_error(std::string("VL Table Not Found!"));
        }

        std::size_t indexBegin;
        std::size_t indexEnd;

        int key, value;

        for (std::string line; std::getline(fileStream, line);) {
            indexBegin = 0;
            indexEnd = 0;

            if (line.empty() || line.at(0) == '*') {
                continue;
            }

            if ((indexEnd = line.find(':')) == line.npos) {
                throw std::runtime_error(std::string("Invalid VL Table!"));
            }

            key = std::stoi(line.substr(indexBegin, indexEnd), 0, 16);

            if ((indexEnd = line.find('{')) == line.npos) {
                throw std::runtime_error(std::string("Invalid VL Table!"));
            }

            indexBegin = indexEnd + 1;

            while (((indexEnd = line.find(',', indexBegin)) != line.npos)) {
                value = std::stoi(line.substr(indexBegin, indexEnd));
                indexBegin = indexEnd + 1;

                vlToOutPortMappings.insert(std::pair<int, int>(key, value));
            }

            if ((indexEnd = line.find('}', indexBegin)) == line.npos) {
                throw std::runtime_error(std::string("Invalid VL Table!"));
            }
            
            value = std::stoi(line.substr(indexBegin, indexEnd));

            vlToOutPortMappings.insert(std::pair<int, int>(key, value));
            
        }

        fileStream.close();
    }

    void VLRouter::routePacket(AFDXMessage *afdxMessage)
    {
        const int vlId = afdxMessage->getVirtualLinkId();
        const auto [portFirst, portEnd] = vlToOutPortMappings.equal_range(vlId);

        if (portFirst == portEnd) {
            throw std::runtime_error(std::string("Key Not Found in VL Table!"));
        }
        
        for (auto iterator = portFirst; iterator != portEnd; ++iterator) {
            
            send((cMessage*) afdxMessage->dup(), "out", iterator->second);

            EV_INFO << "Routing VL[0x" << std::hex << iterator->first << "] -->  PORT[" 
                    << std::dec << iterator->second << "]" << std::endl;
        }
        
    }

}; // namespace afdx

