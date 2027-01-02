// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
#include "NetworkStatistics.h"
#include <sstream>

using namespace omnetpp;

namespace afdx {

Define_Module(NetworkStatistics);

NetworkStatistics *NetworkStatistics::get(cComponent *caller)
{
    return check_and_cast<NetworkStatistics *>(caller->getSimulation()->getSystemModule()->getSubmodule("statistics"));
}

NetworkStatistics::SwitchPort NetworkStatistics::locateSwitchPort(cModule *module)
{
    SwitchPort result;
    for (auto *ancestor = module; ancestor; ancestor = ancestor->getParentModule()) {
        const std::string name = ancestor->getName();
        if (name == "switchPort")
            result.portIndex = ancestor->getIndex();
        if (name == "SwitchA" || name == "SwitchB") {
            result.switchIndex = ancestor->getIndex();
            result.networkA = name == "SwitchA";
            break;
        }
    }
    return result;
}

std::string NetworkStatistics::vlDimension(int vl)
{
    std::ostringstream out;
    out << "vl=0x" << std::hex << vl;
    return out.str();
}

std::string NetworkStatistics::switchDimension(int index)
{
    return "switch=" + std::to_string(index);
}

std::string NetworkStatistics::portDimensions(const SwitchPort& port)
{
    return switchDimension(port.switchIndex) + ",port=" + std::to_string(port.portIndex);
}

simsignal_t NetworkStatistics::statistic(const char *metric, const std::string& dimensions, const char *kind)
{
    const std::string name = std::string(metric) + "[" + dimensions + "]";
    auto found = signals.find(name);
    if (found != signals.end())
        return found->second;

    const auto signal = registerSignal(name.c_str());
    properties.emplace_back(new cProperty(*getProperties()->get("statisticTemplate", kind)));
    auto& property = *properties.back();
    property.addKey("title");
    property.setValue("title", 0, name.c_str());
    property.addKey("metric");
    property.setValue("metric", 0, metric);
    // Also expose each dimension as a result attribute for table/pivot analysis.
    std::istringstream fields(dimensions);
    std::string field;
    while (std::getline(fields, field, ',')) {
        const auto equals = field.find('=');
        const auto key = field.substr(0, equals);
        property.addKey(key.c_str());
        property.setValue(key.c_str(), 0, field.substr(equals + 1).c_str());
    }
    getEnvir()->addResultRecorders(this, signal, name.c_str(), &property);
    signals.emplace(name, signal);
    return signal;
}

void NetworkStatistics::sample(const char *metric, const std::string& dimensions, const char *kind, double value)
{
    Enter_Method_Silent();
    emit(statistic(metric, dimensions, kind), value);
}

void NetworkStatistics::duration(const char *metric, const std::string& dimensions, simtime_t value)
{
    Enter_Method_Silent();
    emit(statistic(metric, dimensions, "latency"), value);
}

void NetworkStatistics::recordDropEvent(const char *metric, const std::string& dimensions)
{
    Enter_Method_Silent();
    emit(statistic(metric, dimensions, "drops"), 1L);
}

void NetworkStatistics::recordSource(int vl, simtime_t creationTime)
{
    // Register zero-event drop counts as soon as a VL becomes active.
    Enter_Method_Silent();
    statistic("queueDrops", vlDimension(vl), "drops");
    statistic("policingDrops", vlDimension(vl), "drops");
    sample("sourceCreationTime", vlDimension(vl), "timestamp", creationTime.dbl());
}

void NetworkStatistics::recordSourceLocalTime(int vl, double localTimeSeconds)
{
    sample("sourceCreationLocalTime", vlDimension(vl), "timestamp", localTimeSeconds);
}

void NetworkStatistics::recordPhyStartLocalTime(int vl, double localTimeSeconds)
{
    sample("phyStartLocalTime", vlDimension(vl), "timestamp", localTimeSeconds);
}

void NetworkStatistics::recordBagWait(int vl, simtime_t value)
{
    duration("bagWaitTime", vlDimension(vl), value);
}

void NetworkStatistics::recordEndSystemLatency(int vl, simtime_t total, simtime_t scheduling)
{
    duration("endSystemLatency", vlDimension(vl), total);
    duration("schedulingLatency", vlDimension(vl), scheduling);
}

void NetworkStatistics::recordReception(int vl, int receiver, simtime_t value)
{
    const auto dimensions = vlDimension(vl);
    duration("endToEndLatency", dimensions, value);
    duration("endToEndLatency", dimensions + ",receiver=" + std::to_string(receiver), value);
}

void NetworkStatistics::recordSwitchQueueing(const SwitchPort& port, int vl, simtime_t value)
{
    if (!port.recorded())
        return;
    const auto sw = switchDimension(port.switchIndex);
    const auto perPort = portDimensions(port);
    duration("switchQueueingTime", sw, value);
    duration("switchQueueingTime", sw + "," + vlDimension(vl), value);
    duration("switchQueueingTime", perPort, value);
    duration("switchQueueingTime", perPort + "," + vlDimension(vl), value);
}

void NetworkStatistics::recordQueueBits(const SwitchPort& port, size_t bits)
{
    if (port.recorded())
        sample("queueLengthBits", portDimensions(port), "occupancy", static_cast<double>(bits));
}

void NetworkStatistics::recordQueueDrop(const SwitchPort& port, int vl)
{
    if (port.recorded()) {
        recordDropEvent("queueDrops", vlDimension(vl));
        recordDropEvent("queueDrops", portDimensions(port) + "," + vlDimension(vl));
    }
}

void NetworkStatistics::recordTokenCredit(int switchIndex, int vl, double bits)
{
    sample("tokenCredit", switchDimension(switchIndex) + "," + vlDimension(vl), "credit", bits);
}

void NetworkStatistics::recordPolicyDrop(int switchIndex, int vl, double deficitBits)
{
    recordDropEvent("policingDrops", vlDimension(vl));
    const auto dimensions = switchDimension(switchIndex) + "," + vlDimension(vl);
    recordDropEvent("policingDrops", dimensions);
    sample("tokenDeficit", dimensions, "credit", deficitBits);
}

void NetworkStatistics::handleMessage(cMessage *)
{
    throw cRuntimeError("NetworkStatistics is a passive collector and accepts no messages");
}

} // namespace afdx
