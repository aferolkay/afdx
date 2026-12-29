#ifndef AFDX_PTP_HPP
#define AFDX_PTP_HPP

#include <omnetpp.h>

#include "inet/clock/contract/ClockTime.h"
#include "inet/clock/common/ClockEvent.h"
#include "inet/common/InitStages.h"

namespace inet {
  class SettableClock;
}

namespace afdx {
  class PtpMessage;

  class Ptp : public omnetpp::cSimpleModule
  {
    public:
      ~Ptp() override;

    protected:
      int numInitStages() const override { return inet::NUM_INIT_STAGES; }

      void initialize() override {}
      void initialize(int stage) override;

      void handleMessage(omnetpp::cMessage *msg) override;

    private:
      void sendSync();
      void handleSync(PtpMessage *frame);
      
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

      inet::ClockEvent *syncTimer = nullptr;
      inet::clocktime_t nextSyncTime;

      uint64_t nextRoundId = 0;

      inet::clocktime_t bag;
      int syncFrameBytes = 64;

  };

} // namespace afdx

#endif