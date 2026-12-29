#pragma once
#include "StyleDifficulty.h"
#include <cstddef>
#include <span>
#include <vector>

namespace rhythm_difficulty
{
    // The numbers that turn the difficulties of a chart's hits into the skill a goal asks for. A skill is on the
    // scale of the difficulties: a player of skill L fails a hit of difficulty d with the chance
    // 1 - exp(-(ln 2 / evenCount) * (d / L)^steepness).
    struct GoalParameters
    {
        // How fast failing grows over one's skill. With 20 a hit 20% over it is failed 38 times as often as one at
        // it, a hit 40% over it nearly always.
        double steepness{20.0};
        // This many hits at one's own skill are all hit half of the time.
        double evenCount{100.0};
        // An accuracy goal: this share of the hits is not failed. Each accuracy goal measures with its own share
        // (Goal::share), so the number is not read from the parameter file.
        double accuracyShare{0.99};
        // The game's gauge (YOUMU HP-01): it starts empty, a hit that is not failed adds gaugeTotal over the count
        // of the hits, a failed hit takes that times gaugeLevel, the gauge stays between 0 and gaugeLimit, and the
        // chart is cleared with gaugePass or more at its end. gaugeLevel is the chart's HP level; charts made
        // from osu! have 9.
        double gaugeTotal{120.0};
        double gaugePass{60.0};
        double gaugeLimit{100.0};
        double gaugeLevel{9.0};
    };

    // False when a number would divide by zero, or a goal could not be reached however high the skill.
    [[nodiscard]] bool AreUsable(const GoalParameters &parameters);

    // The chance that a player of `skill` fails a hit of `difficulty`; 0 for a hit without difficulty.
    [[nodiscard]] double FailChance(double difficulty, double skill, const GoalParameters &parameters);

    // What the hits of a chart ask of any skill: every goal is worked out from them, so they are made once.
    struct HitLoads
    {
        // The highest difficulty; 0 without hits or when no hit has one.
        double hardest{};
        // (difficulty / hardest)^steepness of every hit that has a difficulty. Against the hardest they stay small.
        std::vector<double> loads;
        // All hits, those without a difficulty too.
        std::size_t count{};
    };
    [[nodiscard]] HitLoads LoadsOf(std::span<const double> difficulties, const GoalParameters &parameters);

    // The lowest skill that reaches a goal half of the time, from the difficulties of the hits in their order.
    // 0 without hits or when no hit has a difficulty. The parameters must be usable.
    // No hit is failed: the more hits near the hardest one, the higher.
    [[nodiscard]] double SkillToHitAll(const HitLoads &hits, const GoalParameters &parameters);
    [[nodiscard]] double SkillToHitAll(std::span<const double> difficulties, const GoalParameters &parameters);
    // The hits failed on average are no more than 1 - accuracyShare of all.
    [[nodiscard]] double SkillForAccuracy(const HitLoads &hits, const GoalParameters &parameters);
    [[nodiscard]] double SkillForAccuracy(std::span<const double> difficulties, const GoalParameters &parameters);
    // The gauge, fed each hit's chance of failing, ends at gaugePass or more: hard hits at the end of a chart
    // weigh more than at its start, where the gauge is empty anyway.
    [[nodiscard]] double SkillToClear(std::span<const double> difficulties, const GoalParameters &parameters);

    // StyleNote::difficulty of every hit, in the order of the hits.
    [[nodiscard]] std::vector<double> Difficulties(const StyleResult &style);
    // StyleNote::physical and StyleNote::reading of every hit, in the order of the hits.
    [[nodiscard]] std::vector<double> Physicals(const StyleResult &style);
    [[nodiscard]] std::vector<double> Readings(const StyleResult &style);
} // namespace rhythm_difficulty
