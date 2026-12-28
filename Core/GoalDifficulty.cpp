#include "GoalDifficulty.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace rhythm_difficulty
{
    namespace
    {
        // One value of every hit, in the order of the hits.
        std::vector<double> ValuesOf(const StyleResult &style, double StyleNote::*value)
        {
            std::vector<double> values;
            values.reserve(style.notes.size());
            for (const auto &note : style.notes)
                values.push_back(note.*value);
            return values;
        }

        // The search for a skill: the bound is doubled until it reaches the goal, then the range is halved.
        constexpr int MostDoublings = 64;
        constexpr int Halvings = 50;
        constexpr double BoundGrowth = 2.0;

        double Hardest(std::span<const double> difficulties)
        {
            double hardest = 0.0;
            for (const double difficulty : difficulties)
                hardest = std::max(hardest, difficulty);
            return hardest;
        }

        // The lowest skill `reaches` holds for; it holds for every skill above one it holds for.
        template <typename Reaches> double LowestSkill(double hardest, Reaches reaches)
        {
            if (hardest <= 0.0)
                return 0.0;
            double low = 0.0, high = hardest;
            for (int doubling = 0; doubling < MostDoublings && !reaches(high); ++doubling)
            {
                low = high;
                high *= BoundGrowth;
            }
            for (int halving = 0; halving < Halvings; ++halving)
            {
                const double middle = (low + high) / 2.0;
                if (reaches(middle))
                    high = middle;
                else
                    low = middle;
            }
            return high;
        }

        double FailedShare(std::span<const double> difficulties, double skill, const GoalParameters &parameters)
        {
            double failed = 0.0;
            for (const double difficulty : difficulties)
                failed += FailChance(difficulty, skill, parameters);
            return failed / static_cast<double>(difficulties.size());
        }

        double GaugeAtTheEnd(std::span<const double> difficulties, double skill, const GoalParameters &parameters)
        {
            const double gain = parameters.gaugeTotal / static_cast<double>(difficulties.size());
            double gauge = 0.0;
            for (const double difficulty : difficulties)
            {
                const double failed = FailChance(difficulty, skill, parameters);
                const double change = gain * (1.0 - failed) - gain * parameters.gaugeLevel * failed;
                gauge = std::clamp(gauge + change, 0.0, parameters.gaugeLimit);
            }
            return gauge;
        }
    } // namespace

    bool AreUsable(const GoalParameters &parameters)
    {
        const bool chance = parameters.steepness > 0.0 && parameters.evenCount > 0.0;
        const bool accuracy = parameters.accuracyShare > 0.0 && parameters.accuracyShare < 1.0;
        // A play without a failed hit ends at the smaller of the limit and the total.
        const double most = std::min(parameters.gaugeLimit, parameters.gaugeTotal);
        const bool reachable = parameters.gaugePass > 0.0 && parameters.gaugePass <= most;
        const bool gauge = reachable && parameters.gaugeLevel >= 0.0;
        return chance && accuracy && gauge;
    }

    double FailChance(double difficulty, double skill, const GoalParameters &parameters)
    {
        if (difficulty <= 0.0)
            return 0.0;
        const double load = std::pow(difficulty / skill, parameters.steepness);
        return 1.0 - std::exp(-std::numbers::ln2 / parameters.evenCount * load);
    }

    double SkillToHitAll(std::span<const double> difficulties, const GoalParameters &parameters)
    {
        // Every hit is hit with the chance exp(-(ln 2 / evenCount) * (d / L)^steepness), so all are hit half of
        // the time where the loads add up to evenCount. The loads are taken against the hardest hit to stay small.
        const double hardest = Hardest(difficulties);
        if (hardest <= 0.0)
            return 0.0;
        double loads = 0.0;
        for (const double difficulty : difficulties)
            loads += std::pow(std::max(difficulty, 0.0) / hardest, parameters.steepness);
        return hardest * std::pow(loads / parameters.evenCount, 1.0 / parameters.steepness);
    }

    double SkillForAccuracy(std::span<const double> difficulties, const GoalParameters &parameters)
    {
        const double allowed = 1.0 - parameters.accuracyShare;
        return LowestSkill(Hardest(difficulties), [&](double skill) {
            return FailedShare(difficulties, skill, parameters) <= allowed;
        });
    }

    double SkillToClear(std::span<const double> difficulties, const GoalParameters &parameters)
    {
        return LowestSkill(Hardest(difficulties), [&](double skill) {
            return GaugeAtTheEnd(difficulties, skill, parameters) >= parameters.gaugePass;
        });
    }

    std::vector<double> Difficulties(const StyleResult &style)
    {
        return ValuesOf(style, &StyleNote::difficulty);
    }

    std::vector<double> Physicals(const StyleResult &style)
    {
        return ValuesOf(style, &StyleNote::physical);
    }

    std::vector<double> Readings(const StyleResult &style)
    {
        return ValuesOf(style, &StyleNote::reading);
    }
} // namespace rhythm_difficulty
