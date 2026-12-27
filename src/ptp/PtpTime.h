#ifndef AFDX_PTP_TIME_H
#define AFDX_PTP_TIME_H

#include <cstdint>

#include "inet/clock/contract/ClockTime.h"

namespace afdx {
namespace ptp {

    inline int64_t timestampTickRaw()
    {
        const inet::clocktime_t tick(10, omnetpp::SIMTIME_NS);
        const int64_t raw = tick.raw();

        if (raw <= 0)
            throw omnetpp::cRuntimeError(
                "Simulation time resolution cannot represent 10 ns ticks.");

        return raw;
    }

    // Encode the local clock reading modulo 2^32 ticks.
    // Negative clock readings are supported too.
    inline uint32_t encodeTimestamp(inet::clocktime_t time)
    {
        const int64_t tickRaw = timestampTickRaw();

        if (time.raw() % tickRaw != 0)
            throw omnetpp::cRuntimeError(
                "PTP timestamp is not aligned to 10 ns.");

        const int64_t ticks = time.raw() / tickRaw;

        // Conversion to uint32_t performs modulo 2^32.
        return static_cast<uint32_t>(ticks);
    }

    // Signed difference a - b, accounting for counter wraparound.
    // The actual difference must be strictly within +/- 2^31 ticks.
    inline int64_t timestampDifferenceTicks(uint32_t a, uint32_t b)
    {
        const uint32_t difference = a - b;

        if (difference < 0x80000000u)
            return static_cast<int64_t>(difference);

        return static_cast<int64_t>(difference) - 0x100000000LL;
    }

    // Returns slave time minus master time:
    // positive means the slave is ahead.
    //
    // Uses the project's current femtosecond simulation resolution.
    inline inet::clocktime_t calculateOffset(
        uint32_t t1Ticks,
        uint32_t t2Ticks,
        uint32_t t3Ticks,
        uint32_t t4Ticks)
    {
        const int64_t forward =
            timestampDifferenceTicks(t2Ticks, t1Ticks);

        const int64_t reverse =
            timestampDifferenceTicks(t4Ticks, t3Ticks);

        // Multiply before dividing, preserving half-tick offsets (5 ns).
        const int64_t offsetRaw =
            ((forward - reverse) * timestampTickRaw()) / 2;

        return inet::ClockTime::fromRaw(offsetRaw);
    }

} // namespace ptp
} // namespace afdx

#endif