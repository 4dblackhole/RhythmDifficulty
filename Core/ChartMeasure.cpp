#include "ChartMeasure.h"
#include <algorithm>
#include <limits>
#include <utility>

namespace rhythm_difficulty
{
    namespace
    {
        // The goals of `styles` before any mash is measured: no skill reaches them yet.
        std::vector<StyleGoals> Unreached(const std::vector<StyleResult> &styles)
        {
            std::vector<StyleGoals> goals(styles.size());
            for (std::size_t style = 0; style < styles.size(); ++style)
            {
                goals[style].name = styles[style].name;
                goals[style].skills.fill(std::numeric_limits<double>::infinity());
            }
            return goals;
        }

        // What a way of playing asks of the hits: one value of each kind per hit.
        struct HitValues
        {
            std::vector<double> difficulties;
            std::vector<double> physicals;
            std::vector<double> readings;
        };

        // The goals of one way of playing to lower, and what they are lowered by: the play of `loosening`.
        struct Easier
        {
            std::span<StyleGoals *const> goals;
            Loosening loosening;
            const HitValues &values;
        };

        // Lowers `goal` of every one of the goals whose skill is above that of the play.
        void TakeEasier(const Easier &easier, std::size_t goal, const GoalParameters &parameters)
        {
            const double skill = SkillFor(Goals[goal], easier.values.difficulties, parameters);
            const auto isLowered = [&](const StyleGoals *goals) { return skill < goals->skills[goal]; };
            if (std::ranges::none_of(easier.goals, isLowered))
                return;
            const double physical = SkillFor(Goals[goal], easier.values.physicals, parameters);
            const double reading = SkillFor(Goals[goal], easier.values.readings, parameters);
            for (StyleGoals *goals : easier.goals)
            {
                if (!isLowered(goals))
                    continue;
                goals->skills[goal] = skill;
                goals->physicals[goal] = physical;
                goals->readings[goal] = reading;
                goals->mashes[goal] = easier.loosening.mash;
                goals->buzzes[goal] = easier.loosening.buzzes;
            }
        }

        // One mash of MeasureGoals: the goals it may lower, and those of them the mash is allowed for.
        struct MashGoals
        {
            ChartGoals &goals;
            std::size_t mash{};
            std::array<bool, Goals.size()> allowed{};
            const GoalParameters &parameters;
        };

        // Lowers the goals by `styles`, the chart measured with the mash, buzzed or not. A play without buzzing
        // lowers both kinds of goals, a buzzed one only those of the player who buzzes.
        void TakeEasier(const MashGoals &mash, const std::vector<StyleResult> &styles, bool buzzes)
        {
            if (mash.goals.withBuzz.empty())
                mash.goals = {Unreached(styles), Unreached(styles)};
            for (std::size_t style = 0; style < styles.size(); ++style)
            {
                const HitValues values{Difficulties(styles[style]), Physicals(styles[style]), Readings(styles[style])};
                const std::array both{&mash.goals.withBuzz[style], &mash.goals.withoutBuzz[style]};
                const std::span<StyleGoals *const> lowered(both.data(), buzzes ? 1U : both.size());
                const Easier easier{lowered, {.mash = mash.mash, .buzzes = buzzes}, values};
                for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                {
                    if (mash.allowed[goal])
                        TakeEasier(easier, goal, mash.parameters);
                }
            }
        }
    } // namespace

    double SkillFor(const Goal &goal, std::span<const double> values, const GoalParameters &parameters)
    {
        auto asked = parameters;
        asked.accuracyShare = goal.share.value_or(parameters.accuracyShare);
        return goal.skill(values, asked);
    }

    BuzzWindow BuzzFor(const ParameterFile &file, const JudgementWindows &windows, double mashWindowMs)
    {
        return {.widthMs = file.buzzWidth * mashWindowMs,
                .restMs = file.buzzRest * windows.okMs,
                .fromHits = file.buzzFromHits,
                .fullHits = file.buzzFullHits,
                .midHits = file.buzzMidHits,
                .spreadHits = file.buzzSpreadHits};
    }

    MeasureEnd CheckMeasurable(const MeasureInput &input)
    {
        if (input.chart.mode != MeasuredMode)
            return MeasureEnd::OtherMode;
        const auto &notes = input.chart.notes;
        const auto isEarlier = [](const ChartNote &note, const ChartNote &before) { return note.time < before.time; };
        if (std::ranges::adjacent_find(notes, [&](const ChartNote &before, const ChartNote &note) {
                return isEarlier(note, before);
            }) != notes.end())
            return MeasureEnd::NotesOutOfOrder;
        return AreUsable(input.file) ? MeasureEnd::Measured : MeasureEnd::UnusableNumbers;
    }

    ChartMeasure MeasureChart(const ChartInput &chart, const ParameterFile &file, const OneHandParameters &parameters,
                              const BuzzWindow &buzz, const std::stop_token &stop)
    {
        ChartMeasure measure{.parameters = parameters, .result = MeasureOneHand(chart, parameters, stop)};
        measure.reading = MeasureReading(measure.result.notes, file.reading);
        measure.tempo = ReadTempo(measure.result.notes, file.style.tempo, file.reading.sameGapRatio);
        measure.buzzes = PlanBuzzes(measure.result.notes, measure.tempo, buzz);
        measure.styles = MeasureStyles(
            {measure.result.notes, measure.reading, measure.tempo, measure.parameters, file.style, buzz, stop});
        return measure;
    }

    GoalsMeasure MeasureGoals(const MeasureInput &input)
    {
        const auto &[chart, windows, file, stop] = input;
        GoalsMeasure measure{.end = CheckMeasurable(input)};
        if (measure.end != MeasureEnd::Measured)
            return measure;
        for (std::size_t mash = 0; mash < MashJudgements.size(); ++mash)
        {
            auto parameters = file.parameters;
            parameters.mashWindowMs = MashWindowMs(MashJudgements[mash], windows);
            MashGoals lowered{.goals = measure.goals, .mash = mash, .parameters = file.goal};
            for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                lowered.allowed[goal] = parameters.mashWindowMs <= MashWindowMs(Goals[goal].widest, windows);
            // Without buzzing first: it is the one named when buzzing does not help.
            const auto buzz = BuzzFor(file, windows, parameters.mashWindowMs);
            const std::array ways{BuzzWindow{}, buzz};
            for (std::size_t way = 0; way < (buzz.widthMs > 0.0 ? ways.size() : 1); ++way)
            {
                const auto styles = MeasureChart(chart, file, parameters, ways[way], stop).styles;
                if (stop.stop_requested())
                    return {.end = MeasureEnd::Stopped, .goals = {}};
                TakeEasier(lowered, styles, way > 0);
            }
        }
        return measure;
    }

    StyleGraph MeasureStyleGraph(const MeasureInput &input, const PlayStyle &style, const Loosening &loosening)
    {
        const auto &[chart, windows, file, stop] = input;
        StyleGraph graph{.end = CheckMeasurable(input)};
        if (graph.end != MeasureEnd::Measured)
            return graph;
        auto parameters = file.parameters;
        parameters.mashWindowMs = MashWindowMs(MashJudgements[loosening.mash], windows);
        const auto buzz = loosening.buzzes ? BuzzFor(file, windows, parameters.mashWindowMs) : BuzzWindow{};
        const auto hits = MeasureOneHand(chart, parameters, stop).notes;
        const auto reading = MeasureReading(hits, file.reading);
        const auto tempo = ReadTempo(hits, file.style.tempo, file.reading.sameGapRatio);
        auto measured = MeasureStyle({hits, reading, tempo, parameters, file.style, buzz, stop}, style);
        if (stop.stop_requested())
            return {.end = MeasureEnd::Stopped, .times = {}, .style = {}};
        graph.style = std::move(measured);
        for (const auto &hit : hits)
            graph.times.push_back(hit.time);
        return graph;
    }

    const StyleGoals *EasiestStyle(std::span<const StyleGoals> goals, const Assumption &assumption, std::size_t goal)
    {
        const StyleGoals *easiest = nullptr;
        for (const auto &asked : goals)
        {
            const auto *style = FindPlayStyle(asked.name);
            if (style == nullptr || !Holds(assumption, *style))
                continue;
            if (easiest == nullptr || asked.skills[goal] < easiest->skills[goal])
                easiest = &asked;
        }
        return easiest;
    }
} // namespace rhythm_difficulty
