#include "ParameterFile.h"
#include "TextFields.h"
#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

namespace rhythm_difficulty
{
    namespace
    {
        template <typename Owner> struct NamedNumber
        {
            std::string_view name;
            double Owner::*number;
        };

        constexpr std::array NamedNumbers{
            NamedNumber<OneHandParameters>{"speed_power", &OneHandParameters::speedPower},
            NamedNumber<OneHandParameters>{"long_fatigue_hits", &OneHandParameters::longFatigueHits},
            NamedNumber<OneHandParameters>{"trill_factor", &OneHandParameters::trillFactor},
            NamedNumber<OneHandParameters>{"slide_factor", &OneHandParameters::slideFactor},
            NamedNumber<OneHandParameters>{"exact_slide_factor", &OneHandParameters::exactSlideFactor},
            NamedNumber<OneHandParameters>{"mash_window_ms", &OneHandParameters::mashWindowMs},
            NamedNumber<OneHandParameters>{"stream_factor", &OneHandParameters::streamFactor},
            NamedNumber<OneHandParameters>{"off_hand_factor", &OneHandParameters::offHandFactor},
            NamedNumber<OneHandParameters>{"double_stroke_change_factor", &OneHandParameters::doubleStrokeChangeFactor},
        };

        constexpr std::array ReadingNumbers{
            NamedNumber<ReadingParameters>{"repeat_free_points", &ReadingParameters::repeatFreePoints},
            NamedNumber<ReadingParameters>{"repeat_full_points", &ReadingParameters::repeatFullPoints},
            NamedNumber<ReadingParameters>{"repeat_arrival_scale", &ReadingParameters::repeatArrivalScale},
            NamedNumber<ReadingParameters>{"repeat_arrival_power", &ReadingParameters::repeatArrivalPower},
            NamedNumber<ReadingParameters>{"repeat_bend", &ReadingParameters::repeatBend},
            NamedNumber<ReadingParameters>{"repeat_curve", &ReadingParameters::repeatCurve},
            NamedNumber<ReadingParameters>{"same_gap_ratio", &ReadingParameters::sameGapRatio},
            NamedNumber<ReadingParameters>{"turn_reads", &ReadingParameters::turnReads},
            NamedNumber<ReadingParameters>{"bundle_reads", &ReadingParameters::bundleReads},
            NamedNumber<ReadingParameters>{"odd_bundle_reads", &ReadingParameters::oddBundleReads},
            NamedNumber<ReadingParameters>{"long_bundle_reads", &ReadingParameters::longBundleReads},
            NamedNumber<ReadingParameters>{"free_bundle_notes", &ReadingParameters::freeBundleNotes},
            NamedNumber<ReadingParameters>{"again_share", &ReadingParameters::againShare},
            NamedNumber<ReadingParameters>{"again_before_share", &ReadingParameters::againBeforeShare},
        };

        constexpr std::array StyleNumbers{
            NamedNumber<StyleParameters>{"off_hand_reading_weight", &StyleParameters::offHandReadingWeight},
            NamedNumber<StyleParameters>{"reading_window_ms", &StyleParameters::readingWindowMs},
            NamedNumber<StyleParameters>{"hand_rest_ms", &StyleParameters::handRestMs},
            NamedNumber<StyleParameters>{"physical_base", &StyleParameters::physicalBase},
            NamedNumber<StyleParameters>{"physical_power", &StyleParameters::physicalPower},
            NamedNumber<StyleParameters>{"join_power", &StyleParameters::joinPower},
            NamedNumber<StyleParameters>{"stick_change_factor", &StyleParameters::stickChangeFactor},
            NamedNumber<StyleParameters>{"double_stroke_uneven_reading", &StyleParameters::unevenStrokeReadingWeight},
        };

        // Double strokes on keys, and with sticks.
        constexpr std::array StrokeNumbers{
            NamedNumber<DoubleStrokeParameters>{"double_stroke_same_exact_bpm", &DoubleStrokeParameters::sameExactBpm},
            NamedNumber<DoubleStrokeParameters>{"double_stroke_same_mashed_bpm", &DoubleStrokeParameters::sameMashedBpm},
            NamedNumber<DoubleStrokeParameters>{"double_stroke_kat_don_bpm", &DoubleStrokeParameters::katDonBpm},
            NamedNumber<DoubleStrokeParameters>{"double_stroke_don_kat_bpm", &DoubleStrokeParameters::donKatBpm},
        };
        constexpr std::array StickStrokeNumbers{
            NamedNumber<DoubleStrokeParameters>{"stick_double_stroke_same_exact_bpm",
                                                &DoubleStrokeParameters::sameExactBpm},
            NamedNumber<DoubleStrokeParameters>{"stick_double_stroke_same_mashed_bpm",
                                                &DoubleStrokeParameters::sameMashedBpm},
            NamedNumber<DoubleStrokeParameters>{"stick_double_stroke_kat_don_bpm", &DoubleStrokeParameters::katDonBpm},
            NamedNumber<DoubleStrokeParameters>{"stick_double_stroke_don_kat_bpm", &DoubleStrokeParameters::donKatBpm},
        };

        constexpr std::array GoalNumbers{
            NamedNumber<GoalParameters>{"goal_steepness", &GoalParameters::steepness},
            NamedNumber<GoalParameters>{"goal_even_count", &GoalParameters::evenCount},
            NamedNumber<GoalParameters>{"gauge_total", &GoalParameters::gaugeTotal},
            NamedNumber<GoalParameters>{"gauge_pass", &GoalParameters::gaugePass},
            NamedNumber<GoalParameters>{"gauge_limit", &GoalParameters::gaugeLimit},
            NamedNumber<GoalParameters>{"gauge_level", &GoalParameters::gaugeLevel},
        };

        constexpr std::array LevelNumbers{
            NamedNumber<LevelParameters>{"level_low_difficulty", &LevelParameters::lowDifficulty},
            NamedNumber<LevelParameters>{"level_low", &LevelParameters::lowLevel},
            NamedNumber<LevelParameters>{"level_high_difficulty", &LevelParameters::highDifficulty},
            NamedNumber<LevelParameters>{"level_high", &LevelParameters::highLevel},
        };

        constexpr std::array BuzzNumbers{
            NamedNumber<ParameterFile>{"mono_buzz_width", &ParameterFile::buzzWidth},
            NamedNumber<ParameterFile>{"mono_buzz_rest", &ParameterFile::buzzRest},
            NamedNumber<ParameterFile>{"mono_buzz_from_hits", &ParameterFile::buzzFromHits},
            NamedNumber<ParameterFile>{"mono_buzz_full_hits", &ParameterFile::buzzFullHits},
            NamedNumber<ParameterFile>{"mono_buzz_mid_hits", &ParameterFile::buzzMidHits},
            NamedNumber<ParameterFile>{"mono_buzz_spread_hits", &ParameterFile::buzzSpreadHits},
        };

        constexpr std::array StarNumbers{
            NamedNumber<LevelScale>{"star_scale", &LevelScale::scale},
            NamedNumber<LevelScale>{"star_bend", &LevelScale::bend},
        };

        constexpr std::array TempoNumbers{
            NamedNumber<TempoParameters>{"beat_times", &TempoParameters::beatTimes},
            NamedNumber<TempoParameters>{"tempo_window_ms", &TempoParameters::windowMs},
            NamedNumber<TempoParameters>{"common_gap_share", &TempoParameters::commonShare},
            NamedNumber<TempoParameters>{"slowest_beat_bpm", &TempoParameters::slowestBeatBpm},
            NamedNumber<TempoParameters>{"double_stroke_beat_times", &TempoParameters::strokeBeatTimes},
        };

        constexpr std::string_view MashJudgementName = "mash_judgement";

        constexpr std::string_view RecoveryName = "recovery";
        constexpr std::string_view HeldSpeedName = "held_speed";
        constexpr std::string_view PointGaps = " \t";
        constexpr char PointSeparator = ':';

        // Pairs of `number:number` separated by spaces, each made into a Point. Empty when a part is not two numbers.
        template <typename Point> std::optional<std::vector<Point>> Points(std::string_view text)
        {
            std::vector<Point> points;
            for (auto rest = Trim(text); !rest.empty();)
            {
                const auto part = rest.substr(0, rest.find_first_of(PointGaps));
                rest = Trim(rest.substr(part.size()));
                const auto colon = part.find(PointSeparator);
                if (colon == std::string_view::npos)
                    return std::nullopt;
                const auto first = ParseNumber(part.substr(0, colon)), second = ParseNumber(part.substr(colon + 1));
                if (!first || !second)
                    return std::nullopt;
                points.push_back({*first, *second});
            }
            return points;
        }

        // Replaces `graph` with the points of `value`. False, and the graph stays, when they cannot be read.
        template <typename Point> bool ApplyGraph(std::string_view value, std::vector<Point> &graph)
        {
            auto points = Points<Point>(value);
            if (!points)
                return false;
            graph = std::move(*points);
            return true;
        }

        // False when none of `numbers` has the name.
        template <typename Owner, std::size_t Count>
        bool Set(const std::array<NamedNumber<Owner>, Count> &numbers, std::string_view name, double number,
                 Owner &owner)
        {
            for (const auto &named : numbers)
            {
                if (named.name == name)
                {
                    owner.*named.number = number;
                    return true;
                }
            }
            return false;
        }

        // False, and the judgement stays, when `value` names none of them.
        bool ApplyMashJudgement(std::string_view value, ParameterFile &file)
        {
            for (const auto &named : MashJudgements)
            {
                if (named.name == value)
                {
                    file.mashJudgement = named.window;
                    return true;
                }
            }
            return false;
        }

        // False when the line names nothing known or its value cannot be read.
        bool Apply(std::string_view line, ParameterFile &file)
        {
            auto &parameters = file.parameters;
            const auto equals = line.find('=');
            if (equals == std::string_view::npos)
                return false;
            const auto name = Trim(line.substr(0, equals));
            const auto value = Trim(line.substr(equals + 1));
            if (name == RecoveryName)
                return ApplyGraph(value, parameters.recovery);
            if (name == HeldSpeedName)
                return ApplyGraph(value, parameters.heldSpeed);
            if (name == MashJudgementName)
                return ApplyMashJudgement(value, file);
            const auto parsedNumber = ParseNumber(value);
            if (!parsedNumber)
                return false;
            if (Set(NamedNumbers, name, *parsedNumber, parameters))
                return true;
            if (Set(ReadingNumbers, name, *parsedNumber, file.reading))
                return true;
            if (Set(StyleNumbers, name, *parsedNumber, file.style))
                return true;
            if (Set(StrokeNumbers, name, *parsedNumber, file.style.doubleStrokes))
                return true;
            if (Set(StickStrokeNumbers, name, *parsedNumber, file.style.stickDoubleStrokes))
                return true;
            if (Set(GoalNumbers, name, *parsedNumber, file.goal))
                return true;
            if (Set(TempoNumbers, name, *parsedNumber, file.style.tempo))
                return true;
            if (Set(LevelNumbers, name, *parsedNumber, file.level))
                return true;
            if (Set(StarNumbers, name, *parsedNumber, file.stars))
                return true;
            return Set(BuzzNumbers, name, *parsedNumber, file);
        }
    } // namespace

    namespace
    {
        template <typename Owner, std::size_t Count>
        void List(std::vector<NamedValue> &values, const std::array<NamedNumber<Owner>, Count> &numbers,
                  const Owner &owner)
        {
            for (const auto &named : numbers)
                values.push_back({named.name, std::format("{}", owner.*named.number), true});
        }

        // The points as a parameter file spells them: `first:second` separated by spaces.
        template <typename Point>
        std::string PointsText(const std::vector<Point> &points, double Point::*first, double Point::*second)
        {
            std::string text;
            for (const auto &point : points)
                text += std::format("{}{}{}{}", text.empty() ? "" : " ", point.*first, PointSeparator, point.*second);
            return text;
        }

        std::string_view MashName(const ParameterFile &file)
        {
            for (const auto &named : MashJudgements)
            {
                if (named.window == file.mashJudgement)
                    return named.name;
            }
            return NoMash.name;
        }
    } // namespace

    std::vector<NamedValue> NamedValues(const ParameterFile &file)
    {
        std::vector<NamedValue> values;
        List(values, NamedNumbers, file.parameters);
        values.push_back({MashJudgementName, std::string(MashName(file)), false});
        values.push_back({RecoveryName,
                          PointsText(file.parameters.recovery, &RecoveryPoint::multiple, &RecoveryPoint::share), false});
        values.push_back(
            {HeldSpeedName, PointsText(file.parameters.heldSpeed, &HeldSpeedPoint::hits, &HeldSpeedPoint::bpm), false});
        List(values, ReadingNumbers, file.reading);
        List(values, StyleNumbers, file.style);
        List(values, StrokeNumbers, file.style.doubleStrokes);
        List(values, StickStrokeNumbers, file.style.stickDoubleStrokes);
        List(values, TempoNumbers, file.style.tempo);
        List(values, GoalNumbers, file.goal);
        List(values, LevelNumbers, file.level);
        List(values, StarNumbers, file.stars);
        List(values, BuzzNumbers, file);
        return values;
    }

    namespace
    {
        // The mono buzz numbers of `file` as they are checked: its width and rest in judgement windows.
        BuzzWindow BuzzOf(const ParameterFile &file)
        {
            return {.widthMs = file.buzzWidth,
                    .restMs = file.buzzRest,
                    .fromHits = file.buzzFromHits,
                    .fullHits = file.buzzFullHits,
                    .midHits = file.buzzMidHits,
                    .spreadHits = file.buzzSpreadHits};
        }
    } // namespace

    ParameterFile ReadParameters(std::istream &text)
    {
        ParameterFile file;
        std::string line;
        for (std::size_t lineNumber = 1; std::getline(text, line); ++lineNumber)
        {
            const auto content = Trim(std::string_view(line).substr(0, line.find('#')));
            if (content.empty())
                continue;
            if (!Apply(content, file))
                file.problems.push_back("Line " + std::to_string(lineNumber) + ": '" + std::string(content) +
                                        "' is not a known `name = value`.");
        }
        if (!AreUsable(file.parameters))
        {
            file.problems.push_back("The numbers cannot be used together; the defaults are used instead.");
            file.parameters = {};
        }
        if (!AreUsable(file.reading))
        {
            file.problems.push_back("The reading numbers cannot be used together; the defaults are used instead.");
            file.reading = {};
        }
        if (!AreUsable(file.style))
        {
            file.problems.push_back(
                "The numbers of the ways of playing cannot be used together; the defaults are used instead.");
            file.style = {};
        }
        if (!AreUsable(file.goal))
        {
            file.problems.push_back("The numbers of the goals cannot be used together; the defaults are used instead.");
            file.goal = {};
        }
        if (!AreUsable(file.level))
        {
            file.problems.push_back("No level curve goes through the two levels; the defaults are used instead.");
            file.level = {};
        }
        if (!AreUsable(file.stars))
        {
            file.problems.push_back("The numbers of the star-like value cannot be used; the defaults are used instead.");
            file.stars = DefaultStarScale;
        }
        if (!AreUsable(BuzzOf(file)))
        {
            file.problems.push_back("The numbers of the mono buzz cannot be used together; the defaults are used instead.");
            const ParameterFile defaults;
            file.buzzWidth = defaults.buzzWidth;
            file.buzzRest = defaults.buzzRest;
            file.buzzFromHits = defaults.buzzFromHits;
            file.buzzFullHits = defaults.buzzFullHits;
            file.buzzMidHits = defaults.buzzMidHits;
            file.buzzSpreadHits = defaults.buzzSpreadHits;
        }
        return file;
    }

    bool AreUsable(const ParameterFile &file)
    {
        const std::array usable{AreUsable(file.parameters), AreUsable(file.reading), AreUsable(file.style),
                                AreUsable(file.goal),       AreUsable(file.level),   AreUsable(file.stars),
                                AreUsable(BuzzOf(file))};
        return std::ranges::all_of(usable, [](bool isUsable) { return isUsable; });
    }

    std::string SettingsText(const ParameterFile &file)
    {
        std::string text;
        for (const auto &value : NamedValues(file))
            text += std::format("{} = {}\n", value.name, value.text);
        return text;
    }

    double MashWindowMs(const MashJudgement &mash, const JudgementWindows &windows)
    {
        return mash.window ? windows.*(*mash.window) : 0.0;
    }

    OneHandParameters ParametersFor(const ParameterFile &file, const JudgementWindows &windows)
    {
        auto parameters = file.parameters;
        if (file.mashJudgement)
            parameters.mashWindowMs = windows.*(*file.mashJudgement);
        return parameters;
    }
} // namespace rhythm_difficulty
