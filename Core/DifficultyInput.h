#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rhythm_difficulty
{
    // Chart time in integer microseconds, like YOUMU's RhythmTime.
    using Microseconds = std::chrono::microseconds;

    // Taiko note kinds by YOUMU keyType (the values of YOUMU's TaikoNoteType).
    namespace taiko_key
    {
        inline constexpr int Don = 1;
        inline constexpr int Kat = 2;
        inline constexpr int BigDon = 3;
        inline constexpr int BigKat = 4;
        // Either colour hits it.
        inline constexpr int Purple = 5;
        inline constexpr int Roll = 11;
        inline constexpr int TickRoll = 12;
        inline constexpr int BigRoll = 13;
        inline constexpr int BigTickRoll = 14;
        inline constexpr int Balloon = 15;
        inline constexpr int DengDeng = 16;
        inline constexpr int Buzz = 17;
    } // namespace taiko_key

    struct ChartNote
    {
        Microseconds time{};
        int keyType{};
        // End of a long note (roll, balloon); empty for a hit.
        std::optional<Microseconds> end;
    };

    // What the calculator needs from a chart: the play mode and every note at its compiled time.
    struct ChartInput
    {
        // The YMP `mode`, e.g. "Taiko".
        std::string mode;
        std::vector<ChartNote> notes;
    };
} // namespace rhythm_difficulty
