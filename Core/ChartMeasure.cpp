#include "ChartMeasure.h"
#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace rhythm_difficulty
{
    namespace
    {
        // The goals of every way of playing before any mash is measured: no skill reaches them yet.
        std::vector<StyleGoals> Unreached()
        {
            const auto styles = PlayStyles();
            std::vector<StyleGoals> goals(styles.size());
            for (std::size_t style = 0; style < styles.size(); ++style)
            {
                goals[style].name = styles[style].name;
                goals[style].skills.fill(std::numeric_limits<double>::infinity());
            }
            return goals;
        }

        // A play of one way of playing, for the goals it reaches. What its physical and its reading values ask is
        // worked out when a goal is lowered by the play: most plays lower none.
        class GoalPlay
        {
          public:
            GoalPlay(const StyleResult &style, const Loosening &loosening, const GoalParameters &parameters)
                : style_(style), loosening_(loosening), parameters_(parameters),
                  difficulties_(LoadsOf(Difficulties(style), parameters))
            {
            }

            // Lowers `goal` of every one of `lowered` whose skill is above that of the play.
            void Lower(std::span<StyleGoals *const> lowered, std::size_t goal)
            {
                const double skill = SkillFor(Goals[goal], difficulties_, parameters_);
                for (StyleGoals *goals : lowered)
                {
                    if (skill >= goals->skills[goal])
                        continue;
                    goals->skills[goal] = skill;
                    goals->physicals[goal] = SkillFor(Goals[goal], PhysicalLoads(), parameters_);
                    goals->readings[goal] = SkillFor(Goals[goal], ReadingLoads(), parameters_);
                    goals->mashes[goal] = loosening_.mash;
                    goals->buzzes[goal] = loosening_.buzzes;
                }
            }

          private:
            const HitLoads &PhysicalLoads()
            {
                if (!physicals_)
                    physicals_ = LoadsOf(Physicals(style_), parameters_);
                return *physicals_;
            }
            const HitLoads &ReadingLoads()
            {
                if (!readings_)
                    readings_ = LoadsOf(Readings(style_), parameters_);
                return *readings_;
            }

            const StyleResult &style_;
            Loosening loosening_;
            const GoalParameters &parameters_;
            HitLoads difficulties_;
            std::optional<HitLoads> physicals_;
            std::optional<HitLoads> readings_;
        };

        // One mash of MeasureGoals: the goals it may lower, and those of them the mash is allowed for.
        struct MashGoals
        {
            ChartGoals &goals;
            std::size_t mash{};
            std::array<bool, Goals.size()> allowed{};
            const GoalParameters &parameters;
        };

        // Lowers the goals of way of playing `style` by `played`, one play of it with the mash. A play without buzzing
        // lowers both kinds of goals, a buzzed one only those of the player who buzzes.
        void TakeEasier(const MashGoals &mash, std::size_t style, const StyleResult &played, bool buzzes)
        {
            const std::array both{&mash.goals.withBuzz[style], &mash.goals.withoutBuzz[style]};
            const std::span<StyleGoals *const> lowered(both.data(), buzzes ? 1U : both.size());
            GoalPlay play(played, {.mash = mash.mash, .buzzes = buzzes}, mash.parameters);
            for (std::size_t goal = 0; goal < Goals.size(); ++goal)
            {
                if (mash.allowed[goal])
                    play.Lower(lowered, goal);
            }
        }
    } // namespace

    double SkillFor(const Goal &goal, const HitLoads &hits, const GoalParameters &parameters)
    {
        auto asked = parameters;
        asked.accuracyShare = goal.share.value_or(parameters.accuracyShare);
        return goal.skill(hits, asked);
    }

    double SkillFor(const Goal &goal, std::span<const double> values, const GoalParameters &parameters)
    {
        return SkillFor(goal, LoadsOf(values, parameters), parameters);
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
        // What no mash changes is made once.
        const auto hits = HitsOf(chart);
        const auto reading = MeasureReading(hits, file.reading);
        const auto tempo = ReadTempo(hits, file.style.tempo, file.reading.sameGapRatio);
        const HandCurves curves(file.parameters);
        const auto styles = PlayStyles();
        measure.goals = {Unreached(), Unreached()};
        for (std::size_t mash = 0; mash < MashJudgements.size(); ++mash)
        {
            auto parameters = file.parameters;
            parameters.mashWindowMs = MashWindowMs(MashJudgements[mash], windows);
            MashGoals lowered{.goals = measure.goals, .mash = mash, .parameters = file.goal};
            for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                lowered.allowed[goal] = parameters.mashWindowMs <= MashWindowMs(Goals[goal].widest, windows);
            const StyleInput played{hits, reading, tempo, parameters, file.style,
                                    BuzzFor(file, windows, parameters.mashWindowMs), stop};
            const auto buzzedPlay = PlanBuzzedPlay(played);
            HandLevels hands(curves);
            for (std::size_t style = 0; style < styles.size(); ++style)
            {
                const auto loose = MeasureLoosely(played, styles[style], buzzedPlay, hands);
                if (stop.stop_requested())
                    return {.end = MeasureEnd::Stopped, .goals = {}};
                // Without buzzing first: it is the one named when buzzing does not help.
                TakeEasier(lowered, style, loose.plain, false);
                if (loose.buzzed)
                    TakeEasier(lowered, style, *loose.buzzed, true);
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
        const auto hits = HitsOf(chart);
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
