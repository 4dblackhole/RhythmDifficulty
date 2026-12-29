#pragma once
#include "DifficultyInput.h"
#include "GoalDifficulty.h"
#include "OneHandDifficulty.h"
#include "OneHandParameters.h"
#include "JudgementWindows.h"
#include "ParameterFile.h"
#include "PlayStyle.h"
#include "ReadingDifficulty.h"
#include "StyleDifficulty.h"
#include <array>
#include <optional>
#include <span>
#include <stop_token>
#include <string_view>
#include <vector>

namespace rhythm_difficulty
{
    // A chart measured with one mash window: one hand, the reading, the tempo and every way of playing.
    struct ChartMeasure
    {
        OneHandParameters parameters;
        OneHandResult result;
        ReadingResult reading;
        Tempo tempo;
        // What is buzzed with this measure's window (the same for every way of playing).
        BuzzPlan buzzes;
        std::vector<StyleResult> styles;
    };

    // What may be buzzed with a mash window: hits within the file's `mono_buzz_width` times the window, and the rest after
    // a buzzed run from `mono_buzz_rest` times the 可 window of `windows`.
    [[nodiscard]] BuzzWindow BuzzFor(const ParameterFile &file, const JudgementWindows &windows, double mashWindowMs);

    // One way to hit a chart loosely: a mash, with or without buzzing within its window.
    struct Loosening
    {
        // The index of the mash in MashJudgements.
        std::size_t mash{};
        bool buzzes{};
    };

    // The mode the calculator measures (ChartInput::mode).
    inline constexpr std::string_view MeasuredMode = "Taiko";

    // How a measurement ended: with its values, or why without them.
    enum class MeasureEnd
    {
        Measured,
        // The stop token asked for it.
        Stopped,
        // The chart is of another mode than MeasuredMode.
        OtherMode,
        // A note comes before the note ahead of it in the chart.
        NotesOutOfOrder,
        // The numbers cannot be used together (AreUsable of the ParameterFile).
        UnusableNumbers,
    };

    // What a measurement is made of. The references must outlive the call.
    struct MeasureInput
    {
        const ChartInput &chart;
        // The judgement windows of the play: the mash windows are made from them.
        const JudgementWindows &windows;
        const ParameterFile &file;
        // Looked at every few milliseconds; when it asks for it the measurement ends with MeasureEnd::Stopped.
        std::stop_token stop{};
    };

    // Measured when the chart of `input` can be measured with its numbers; otherwise why not.
    [[nodiscard]] MeasureEnd CheckMeasurable(const MeasureInput &input);

    // `parameters` are the one-hand numbers to use (ParametersFor, or the file's with another mash window), `mono_buzz`
    // what may be buzzed (BuzzFor, or nothing). The chart must be measurable (CheckMeasurable). When `stop` asks
    // for it the measure is not complete.
    [[nodiscard]] ChartMeasure MeasureChart(const ChartInput &chart, const ParameterFile &file,
                                            const OneHandParameters &parameters, const BuzzWindow &buzz,
                                            const std::stop_token &stop = {});

    // What a player sets out to do with a chart. Each goal allows mashing up to a judgement window: a perfect play
    // and a high accuracy the 良 window, a play without a miss the 可 window. The player may mash by less, and may
    // buzz within the window or not, so the chart is measured with every mash the goal allows, with and without
    // buzzing, and the goal's value is the lowest of the skills that reach it half of the time: a wider window or
    // the choice to buzz never makes a goal harder.
    struct Goal
    {
        std::string_view title;
        std::string_view consoleTitle;
        // The name in the JSON.
        std::string_view key;
        // The widest mash the goal allows.
        MashJudgement widest;
        double (*skill)(const HitLoads &hits, const GoalParameters &parameters){};
        // An accuracy goal: the share of the hits that is not failed (GoalParameters::accuracyShare for `skill`).
        std::optional<double> share;
    };
    // A perfect play and the accuracies of 99% and 96% may mash within the 良 window; the full combo, and 90% and
    // 85%, which stand for a clear, within the 可 window.
    inline constexpr std::array Goals{
        Goal{"퍼펙트", "perfect", "perfect", GreatMash, &SkillToHitAll},
        Goal{"풀콤보", "full combo", "full_combo", OkMash, &SkillToHitAll},
        Goal{"99%", "99%", "accuracy_99", GreatMash, &SkillForAccuracy, 0.99},
        Goal{"96%", "96%", "accuracy_96", GreatMash, &SkillForAccuracy, 0.96},
        Goal{"90%", "90%", "accuracy_90", OkMash, &SkillForAccuracy, 0.90},
        Goal{"85%", "85%", "accuracy_85", OkMash, &SkillForAccuracy, 0.85},
    };

    // The goal whose skill the star-like value is made from: a full combo.
    inline constexpr std::size_t StarGoal = 1;
    static_assert(Goals[StarGoal].key == "full_combo");

    // The skill `goal` asks for, from one value per hit in the order of the hits or from what they ask
    // (GoalDifficulty.h).
    [[nodiscard]] double SkillFor(const Goal &goal, const HitLoads &hits, const GoalParameters &parameters);
    [[nodiscard]] double SkillFor(const Goal &goal, std::span<const double> values, const GoalParameters &parameters);

    // The skill each goal asks of one way of playing, in the order of Goals.
    struct StyleGoals
    {
        std::string_view name;
        std::array<double, Goals.size()> skills{};
        // What the goal would ask if only the physical values of the hits counted, and if only their reading
        // values did: the goal's skill from StyleNote::physical and from StyleNote::reading, hit the way the
        // skill was reached with (the same mash, buzzed or not). They are on the scales of those values.
        std::array<double, Goals.size()> physicals{};
        std::array<double, Goals.size()> readings{};
        // The mash each skill was reached with: its index in MashJudgements. The narrower one when two are level.
        std::array<std::size_t, Goals.size()> mashes{};
        // True where the skill was reached with buzzing within that mash window; without, when the two are level.
        std::array<bool, Goals.size()> buzzes{};
    };

    // The goals of a chart for a player who buzzes (mono buzz) and for one who does not. Each has one per way of
    // playing, in the order of PlayStyles().
    struct ChartGoals
    {
        // The player may buzz: each skill is the lower of the play with buzzing and the play without it.
        std::vector<StyleGoals> withBuzz;
        // The player never buzzes.
        std::vector<StyleGoals> withoutBuzz;
    };

    // The goals of a chart, or why there are none: `goals` is empty unless `end` is Measured.
    struct GoalsMeasure
    {
        MeasureEnd end{MeasureEnd::Measured};
        ChartGoals goals;
    };

    // The numbers of a chart without its graphs. The chart is measured for each of MashJudgements, without
    // buzzing and, where the window lets hits be buzzed, with it. One call holds the values of every way of
    // playing for a player who buzzes and for one who does not; EasiestStyle picks among them by what is played
    // with and by whether double strokes are used.
    [[nodiscard]] GoalsMeasure MeasureGoals(const MeasureInput &input);

    // One way of playing over the whole chart, hit one way: what its graphs are drawn from.
    struct StyleGraph
    {
        MeasureEnd end{MeasureEnd::Measured};
        // The time of every hit, in the order of the hits. Empty unless `end` is Measured, like `style.notes`.
        std::vector<Microseconds> times;
        // Per hit the hand and the physical, the reading and the difficulty value (StyleNote).
        StyleResult style;
    };

    // The graphs of `style` when the chart is hit the way of `loosening`: StyleGoals::mashes and buzzes name the
    // one each goal's value was reached with. `loosening.mash` must be an index of MashJudgements.
    [[nodiscard]] StyleGraph MeasureStyleGraph(const MeasureInput &input, const PlayStyle &style,
                                               const Loosening &loosening);

    // Of the ways of playing `assumption` holds, the one that asks the lowest skill for `goal` (an index of Goals;
    // a full combo unless named), the first of them when several are level: under that assumption the chart's own
    // level and star-like value are those of the full combo's. Null when `goals` has none of them.
    [[nodiscard]] const StyleGoals *EasiestStyle(std::span<const StyleGoals> goals, const Assumption &assumption,
                                                 std::size_t goal = StarGoal);
} // namespace rhythm_difficulty
