//
// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//

#include "AFDXMarshall.h"

namespace afdx {

Define_Module(AFDXMarshall);

void AFDXMarshall::initialize()
{
    this->delay = par("delay");
    trafficSourceTimeSignal = registerSignal("trafficSourceTime");
}

void AFDXMarshall::handleMessage(cMessage *msg)
{
    if (!(msg->isSelfMessage())) //new message received
    {
        scheduleAt(simTime() + this->delay, msg); //delay the message
    }
    else	//delayed message received
    {
        AFDXMessage *afdxMsg = this->createAFDXMessage(msg);
        send(afdxMsg, "out");
    }
}

AFDXMessage* AFDXMarshall::createAFDXMessage(cMessage *msg)
{
    SubsystemMessage *temp = check_and_cast<SubsystemMessage*>(msg);
    AFDXMessage *afdxMsg = new AFDXMessage();
    afdxMsg->setPartitionId(temp->getPartitionId());
    int length = temp->getPacketLength() + par("frameHeaderLength").intValue();
    afdxMsg->setByteLength(length);
    afdxMsg->setKind(temp->getKind());
    afdxMsg->setPriority(temp->getPriority());
    afdxMsg->setTimestamp(temp->getCreationTime());
    delete temp;

    afdxMsg->setNetworkId(par("networkId").intValue());
    afdxMsg->setEquipmentId(par("equipmentId").intValue());
    afdxMsg->setInterfaceId(par("interfaceId").intValue());
    afdxMsg->setVirtualLinkId(par("virtualLinkId").intValue());
    afdxMsg->setKind(afdxMsg->getVirtualLinkId());
    afdxMsg->setSeqNum(par("seqNum").intValue());
    afdxMsg->setUdpSrcPort(par("udpSrcPort").intValue());
    afdxMsg->setUdpDestPort(par("udpDestPort").intValue());
    afdxMsg->setBagValue(par("BAG").doubleValue());
    afdxMsg->setRho(par("rho").doubleValue());
    afdxMsg->setSigma(par("sigma").doubleValue());

    afdxMsg->setAFDXMarshallingTime(simTime());
    emit(trafficSourceTimeSignal, afdxMsg->getCreationTime());

    return afdxMsg;

}

}
