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

      uint64_t getClockGeneration() const { return clockGeneration; }

    protected:
      int numInitStages() const override { return inet::NUM_INIT_STAGES; }

      void initialize() override {}
      void initialize(int stage) override;

      void handleMessage(omnetpp::cMessage *msg) override;

    private:
      void sendSync();
      void sendDelayReq(uint64_t roundId);
      void sendDelayResp(uint64_t roundId);

      void handleSync(PtpMessage *frame);
      void handleDelayReq(PtpMessage *frame);
      void handleDelayResp(PtpMessage *frame);

      int computeDelayRespFrameBytes() const;

      void applyCalculatedOffset(uint64_t roundId);

      void validityCheck();

    private:
      struct SlaveRoundState
      {
          uint32_t t1Ticks = 0;
          uint32_t t2Ticks = 0;
          int interfaceId = -1;
          bool delayReqQueued = false;

          uint32_t t3Ticks = 0;
          bool hasT3 = false;

          uint32_t t4Ticks = 0;
          bool hasT4 = false;

          bool delayRespReceived = false;

          inet::clocktime_t estimatedOffset = 0;
          bool hasOffset = false;

          uint64_t clockGeneration = 0;
          bool correctionApplied = false;
      };

      struct MasterSlaveTimestamps
      {
          uint32_t t4Ticks = 0;
          bool hasT4 = false;
      };

      struct MasterRoundState
      {
          std::map<int, MasterSlaveTimestamps> slaves;

          inet::clocktime_t responseDeadline;
          bool responseQueued = false;
      };

      std::map<uint64_t, MasterRoundState> masterRounds;

      bool enabled = false;
      bool masterRole = false;
    
      int esId = -1;
      int masterId = -1;
    
      int syncVirtualLinkId = -1;
      int delayReqVirtualLinkId = -1;
    
      inet::clocktime_t offset;
      inet::clocktime_t syncInterval;
      inet::clocktime_t responseTimeout;
    
      inet::SettableClock *clock = nullptr;

      inet::ClockEvent *syncTimer = nullptr;
      inet::clocktime_t nextSyncTime;

      inet::ClockEvent *delayReqTimer = nullptr;
      uint64_t pendingRequestRoundId = 0;

      inet::ClockEvent *delayRespTimer = nullptr;
      uint64_t responseRoundId = 0;

      uint64_t nextRoundId = 0;

      inet::clocktime_t bag;
      int syncFrameBytes = 64;

      std::map<uint64_t, SlaveRoundState> slaveRounds;
      
      bool haveAcceptedRound = false;
      uint64_t lastAcceptedRound = 0;

      int delayReqFrameBytes = 64;

      bool applyClockCorrection = false;

      uint64_t clockGeneration = 0; /* increased whenever PTP module actually steps its clock */
  };

} // namespace afdx

#endif