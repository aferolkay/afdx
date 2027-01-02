// Copyright (C) 2022 Ipek Gokce
//
// SPDX-License-Identifier: LGPL-3.0-or-later
#ifndef AFDX_NETWORKSTATISTICS_H
#define AFDX_NETWORKSTATISTICS_H

#include <omnetpp.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace afdx {

// A simulation-owned, passive result collector. It never schedules events or
// modifies frames. Dynamic statistic templates keep each aggregation explicit.
class NetworkStatistics : public omnetpp::cSimpleModule
{
  public:
    struct SwitchPort {
        int switchIndex = -1;
        int portIndex = -1;
        bool networkA = false;
        bool recorded() const { return networkA && switchIndex >= 0 && portIndex >= 0; }
    };

    static NetworkStatistics *get(omnetpp::cComponent *caller);
    static SwitchPort locateSwitchPort(omnetpp::cModule *module);

    void recordSource(int vl, omnetpp::simtime_t creationTime);
    void recordSourceLocalTime(int vl, double localTimeSeconds);
    void recordPhyStartLocalTime(int vl, double localTimeSeconds);
    void recordBagWait(int vl, omnetpp::simtime_t duration);
    void recordEndSystemLatency(int vl, omnetpp::simtime_t total, omnetpp::simtime_t scheduling);
    void recordReception(int vl, int receiver, omnetpp::simtime_t duration);
    void recordSwitchQueueing(const SwitchPort& port, int vl, omnetpp::simtime_t duration);
    void recordQueueBits(const SwitchPort& port, size_t bits);
    void recordQueueDrop(const SwitchPort& port, int vl);
    void recordTokenCredit(int switchIndex, int vl, double bits);
    void recordPolicyDrop(int switchIndex, int vl, double deficitBits);

  protected:
    virtual void handleMessage(omnetpp::cMessage *) override;

  private:
    std::map<std::string, omnetpp::simsignal_t> signals;
    // Result recorders retain the template pointer until finish().
    std::vector<std::unique_ptr<omnetpp::cProperty>> properties;
    static std::string vlDimension(int vl);
    static std::string switchDimension(int index);
    static std::string portDimensions(const SwitchPort& port);
    omnetpp::simsignal_t statistic(const char *metric, const std::string& dimensions, const char *kind);
    void sample(const char *metric, const std::string& dimensions, const char *kind, double value);
    void duration(const char *metric, const std::string& dimensions, omnetpp::simtime_t value);
    void recordDropEvent(const char *metric, const std::string& dimensions);
};

} // namespace afdx
#endif
