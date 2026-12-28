#pragma once
#include "DifficultyInput.h"
#include "OneHandDifficulty.h"
#include "ReadingDifficulty.h"
#include "ReportWriter.h"
#include "StyleDifficulty.h"
#include <cmath>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_support
{
    using TestList = std::vector<std::pair<const char *, std::function<void()>>>;

    inline void Check(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    inline void CheckNear(double value, double expected, double tolerance, const std::string &what)
    {
        Check(std::abs(value - expected) <= tolerance,
              what + ": expected " + std::to_string(expected) + ", got " + std::to_string(value));
    }

    inline rhythm_difficulty::Microseconds FromMs(double milliseconds)
    {
        return rhythm_difficulty::Microseconds(static_cast<long long>(std::llround(milliseconds * 1000.0)));
    }

    // One-hand 8th notes at `bpm` are this far apart.
    inline double EighthGapMs(double bpm)
    {
        return 30000.0 / bpm;
    }

    // `count` hits every `gapMs` from `startMs`, with the key types in turn.
    inline void Add(std::vector<rhythm_difficulty::ChartNote> &notes, std::size_t count, double gapMs,
                    std::vector<int> keys, double startMs = 0.0)
    {
        for (std::size_t index = 0; index < count; ++index)
            notes.push_back({FromMs(startMs + gapMs * static_cast<double>(index)), keys[index % keys.size()], {}});
    }

    // One-hand 8th notes at BPM 250.
    inline constexpr double SlotMs = 120.0;

    // One note per letter every `slotMs`: d is don, k is kat, a space is a slot without a note.
    inline std::vector<rhythm_difficulty::ChartNote> Pattern(std::string_view text, std::size_t times,
                                                             double slotMs = SlotMs)
    {
        std::vector<rhythm_difficulty::ChartNote> notes;
        double timeMs = 0.0;
        for (std::size_t round = 0; round < times; ++round)
        {
            for (const char letter : text)
            {
                const int key = letter == 'd' ? rhythm_difficulty::taiko_key::Don : rhythm_difficulty::taiko_key::Kat;
                if (letter != ' ')
                    notes.push_back({FromMs(timeMs), key, {}});
                timeMs += slotMs;
            }
        }
        return notes;
    }

    // One note per letter. `gapsMs` are the gaps between the notes, taken in turns from the first on.
    inline std::vector<rhythm_difficulty::ChartNote> Gapped(std::string_view colours, const std::vector<double> &gapsMs)
    {
        std::vector<rhythm_difficulty::ChartNote> notes;
        double timeMs = 0.0;
        for (std::size_t index = 0; index < colours.size(); ++index)
        {
            if (index > 0)
                timeMs += gapsMs[(index - 1) % gapsMs.size()];
            const int key =
                colours[index] == 'd' ? rhythm_difficulty::taiko_key::Don : rhythm_difficulty::taiko_key::Kat;
            notes.push_back({FromMs(timeMs), key, {}});
        }
        return notes;
    }

    // A chart measured with the default numbers, and everything a report of it needs.
    struct MeasuredChart
    {
        rhythm_difficulty::ChartInput chart;
        rhythm_difficulty::OneHandParameters parameters;
        rhythm_difficulty::ReadingParameters readingParameters;
        rhythm_difficulty::StyleParameters styleParameters;
        rhythm_difficulty::OneHandResult result;
        rhythm_difficulty::ReadingResult reading;
        rhythm_difficulty::Tempo tempo;
        std::vector<rhythm_difficulty::StyleResult> styles;

        explicit MeasuredChart(rhythm_difficulty::ChartInput input, rhythm_difficulty::StyleParameters style = {})
            : chart(std::move(input)), styleParameters(style),
              result(rhythm_difficulty::MeasureOneHand(chart, parameters)),
              reading(rhythm_difficulty::MeasureReading(result.notes, readingParameters)),
              tempo(rhythm_difficulty::ReadTempo(result.notes, styleParameters.tempo, readingParameters.sameGapRatio)),
              styles(rhythm_difficulty::MeasureStyles({result.notes, reading, tempo, parameters, styleParameters}))
        {
        }

        [[nodiscard]] rhythm_difficulty::ReportInput Report(std::string title, std::string version) const
        {
            return {std::move(title), std::move(version), chart,  result,         parameters,
                    reading,          readingParameters,  styles, styleParameters};
        }
    };
} // namespace test_support
