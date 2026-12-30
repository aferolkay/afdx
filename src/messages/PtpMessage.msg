import messages.AFDXMessage;

namespace afdx;

enum PtpMessageType
{
    PTP_UNSPECIFIED = -1;
    PTP_SYNC = 0;
    PTP_DELAY_REQ = 1;
    PTP_DELAY_RESP = 9;
}

cplusplus(h) {{
    
    inline constexpr uint32_t INVALID_TICK = 0xFFFFFFFF;
}}
struct PtpDelayResponseEntry
{
    // Master's DELAY_REQ reception timestamp, in 10 ns ticks.
    uint32_t t4Ticks = 0;
}

message PtpMessage extends AFDXMessage
{
    etherType = 0x88F7;

    int ptpMessageType @enum(PtpMessageType) = PTP_UNSPECIFIED;

    // Identifies the synchronization exchange.
    uint64_t roundId = 0;

    int masterId = -1;
    int senderId = -1;

    // SYNC: filled by the master's transmitting MAC.
    bool hasT1 = false;
    uint32_t t1Ticks = 0;

    // DELAY_RESP: table containing the slaves' t4 values.
    PtpDelayResponseEntry responses[];

    // Local reception metadata, filled by the receiving ES MAC.
    // These fields do not represent transmitted payload bytes.
    bool hasRxTimestamp = false;
    uint32_t rxTimestampTicks = 0;
    int rxInterfaceId = -1;

    // Local transmit instruction, not transmitted payload.
    // 0 = both enabled planes, 1 = A only, 2 = B only.
    int txInterfaceId = 0;

    uint64_t rxClockGeneration = 0;
}