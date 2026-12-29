#ifndef AFDX_PTP_HPP
#define AFDX_PTP_HPP

#include <omnetpp.h>

#include <cstdint>
#include <map>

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
    public:
    ~Ptp() override;
    
      void recordDelayReqRx(uint64_t roundId, int slaveId, int interfaceId, uint32_t t4Ticks);
      void recordDelayReqTx(uint64_t roundId, int interfaceId, uint32_t t3Ticks);

    protected:
      int numInitStages() const override { return inet::NUM_INIT_STAGES; }

      void initialize() override {}
      void initialize(int stage) override;

      void handleMessage(omnetpp::cMessage *msg) override;

    private:
      void sendSync();
      void sendDelayReq(uint64_t roundId);
      void handleSync(PtpMessage *frame);
      void handleDelayReq(PtpMessage *frame);

      void validityCheck();

    private:
      struct SlaveRoundState
      {
          uint32_t t1Ticks = 0;
          uint32_t t2Ticks = 0;
          int interfaceId = -1;
          bool delayReqQueued = false;

          uint32_t t3Ticks[2] = {};
          bool hasT3[2] = {};
      };

      struct MasterSlaveTimestamps
      {
          // Index 0 = plane A; index 1 = plane B.
          uint32_t t4Ticks[2] = {};
          bool hasT4[2] = {};
      };

      struct MasterRoundState
      {
          std::map<int, MasterSlaveTimestamps> slaves;
      };

      std::map<uint64_t, MasterRoundState> masterRounds;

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

      std::map<uint64_t, SlaveRoundState> slaveRounds;
      
      bool haveAcceptedRound = false;
      uint64_t lastAcceptedRound = 0;

      int delayReqFrameBytes = 64;
  };

} // namespace afdx

#endif