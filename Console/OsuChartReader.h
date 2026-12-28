#pragma once
#include "DifficultyInput.h"
#include "JudgementWindows.h"
#include <filesystem>
#include <istream>
#include <optional>
#include <string>

namespace rhythm_difficulty
{
    // Test input only: a native osu!taiko chart (`Mode: 1`) as calculator input. In YOUMU the editor
    // passes the compiled YMP notes instead.
    // The windows of an OverallDifficulty of 0 to 10, by the formulas of the osu! wiki (Gameplay/Judgement/osu!taiko):
    // GREAT 50 - 3 OD; OK 120 - 8 OD up to OD 5 and 110 - 6 OD from there. The rounding osu! does (up to 1.5 ms
    // shorter) is left out.
    [[nodiscard]] JudgementWindows OsuTaikoWindows(double overallDifficulty);

    struct OsuChart
    {
        std::string title;
        std::string version;
        // `OverallDifficulty` of the chart; osu!'s own default when the file has none.
        double overallDifficulty{5.0};
        JudgementWindows windows{OsuTaikoWindows(5.0)};
        ChartInput input;
    };

    // The chart, or why it could not be read.
    struct OsuChartRead
    {
        // Empty when the text is not a chart the calculator takes.
        std::optional<OsuChart> chart;
        // The first thing that could not be read; empty with a chart.
        std::string problem;
    };

    // Hits from the hit sound (whistle or clap = kat, finish = big), sliders as rolls, spinners as
    // balloons. Times are osu! milliseconds turned into microseconds.
    [[nodiscard]] OsuChartRead ReadOsuChart(std::istream &text);
    // A file that cannot be opened is a problem too.
    [[nodiscard]] OsuChartRead ReadOsuChart(const std::filesystem::path &path);
} // namespace rhythm_difficulty
