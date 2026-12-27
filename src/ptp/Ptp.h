#ifndef AFDX_PTP_HPP
#define AFDX_PTP_HPP

#include <omnetpp.h>

#include "inet/clock/contract/ClockTime.h"

namespace inet {
  class SettableClock;
}

namespace afdx {

  class Ptp : public omnetpp::cSimpleModule
  {
    protected:
      void initialize() override;
      void handleMessage(omnetpp::cMessage *msg) override;

    private:
      void validityCheck();

    private:
      bool enabled = false;
      bool masterRole = false;
    
      int esId = -1;
      int masterId = -1;
    
      int syncVirtualLinkId = -1;
      int delayReqVirtualLinkId = -1;
    
      inet::clocktime_t syncInterval;
      inet::clocktime_t responseTimeout;
    
      inet::SettableClock *clock = nullptr;
  };

} // namespace afdx

#endif