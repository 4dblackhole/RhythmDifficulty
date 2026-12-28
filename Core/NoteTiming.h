#pragma once
#include "DifficultyInput.h"
#include <chrono>

namespace rhythm_difficulty
{
    // The gap of one-hand 8th notes at 1 BPM, in milliseconds: a speed or reading value is this over a gap.
    inline constexpr double EighthGapMsAtOneBpm = 30000.0;
    // Two hits at the same time still count as this far apart.
    inline constexpr double ShortestGapMs = 1.0;

    [[nodiscard]] inline double Milliseconds(Microseconds time)
    {
        return std::chrono::duration<double, std::milli>(time).count();
    }
} // namespace rhythm_difficulty
