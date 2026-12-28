#pragma once
#include "ChartMeasure.h"
#include "DifficultyInput.h"
#include "GoalDifficulty.h"
#include "OneHandDifficulty.h"
#include "OneHandParameters.h"
#include "OsuChartReader.h"
#include "ReadingDifficulty.h"
#include "StyleDifficulty.h"
#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace rhythm_difficulty
{
    // What a way of playing is listed with: of each listed value, the level this share of its hits lie above
    // (ValueExceededBy). The mean is not listed: easy stretches say little about how hard a chart is.
    struct ListedShare
    {
        double share{};
        std::string_view title;
        std::string_view consoleTitle;
    };
    inline constexpr std::array ListedShares{
        ListedShare{0.5, "중앙값", "median"},
        ListedShare{0.10, "상위 10%", "top 10%"},
        ListedShare{0.05, "상위 5%", "top 5%"},
        ListedShare{0.01, "상위 1%", "top 1%"},
    };

    struct ListedValue
    {
        double StyleNote::*value{};
        std::string_view title;
        std::string_view consoleTitle;
    };
    inline constexpr std::array ListedValues{
        ListedValue{&StyleNote::physical, "피지컬", "physical"},
        ListedValue{&StyleNote::reading, "리딩", "reading"},
        ListedValue{&StyleNote::difficulty, "최종", "difficulty"},
    };

    struct ReportInput
    {
        std::string title;
        std::string version;
        const ChartInput &chart;
        const OneHandResult &result;
        const OneHandParameters &parameters;
        // One reading note per hit of `result`.
        const ReadingResult &reading;
        const ReadingParameters &readingParameters;
        // One result per way of playing, each with one note per hit of `result`.
        const std::vector<StyleResult> &styles;
        const StyleParameters &styleParameters;
        // The chart's OverallDifficulty and its judgement windows; `parameters` holds the mash window in use.
        double overallDifficulty{};
        JudgementWindows windows;
        // The skill each goal asks of each way of playing (MeasureGoals), and the numbers they were made with.
        std::span<const StyleGoals> goals;
        GoalParameters goalParameters;
        // Every name of the parameter file with the value in use (NamedValues).
        std::vector<NamedValue> settings;
        // The curve that turns a goal's skill into the level shown for it.
        LevelParameters levelParameters;
        // The curve that turns a full combo's skill into the star-like value.
        LevelScale starScale{DefaultStarScale};
        // What is buzzed in the measure the report shows: empty, or one leader per hit of `result` (BuzzPlan).
        BuzzPlan buzzes;
        // The goals of a player who never buzzes (ChartGoals::withoutBuzz); `goals` are those of one who may.
        std::span<const StyleGoals> goalsWithoutBuzz;
    };

    // The whole report as one self-contained HTML page: the summary, the ways of playing, the speeds, levels and
    // reading values over the whole chart, a scrolling close-up with the notes and each finger's used stamina, and
    // the numbers used.
    [[nodiscard]] std::string ReportHtml(const ReportInput &input);
    // False when the file could not be written.
    [[nodiscard]] bool WriteReport(const std::filesystem::path &path, const ReportInput &input);

    // Everything the tool measured as JSON, for other programs to read (the README lists the names):
    // the hits, the judgement windows, the reading, the goals with their levels, the ways of playing with the choices each is made
    // of, per way of playing the hands and the physical, reading and difficulty values of every hit with their
    // peaks and listed shares, and every name of the parameter file with its value.
    [[nodiscard]] std::string StyleDataJson(const ReportInput &input);
    // False when the file could not be written.
    [[nodiscard]] bool WriteStyleData(const std::filesystem::path &path, const ReportInput &input);
} // namespace rhythm_difficulty
