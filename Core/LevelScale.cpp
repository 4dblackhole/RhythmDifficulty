#include "LevelScale.h"
#include <cmath>

namespace rhythm_difficulty
{
    namespace
    {
        // The bend is looked for between these, halving the range of its logarithm this many times: far more than a
        // double can tell apart.
        constexpr double SmallestBend = 1e-9, LargestBend = 1e12;
        constexpr int Halvings = 200;

        // How many times the levels of the lower point the higher point has on the curve with this bend. It grows
        // with the bend, from 1 to highDifficulty / lowDifficulty (a straight line).
        double LevelRatio(const LevelParameters &parameters, double bend)
        {
            return std::log1p(parameters.highDifficulty / bend) / std::log1p(parameters.lowDifficulty / bend);
        }
    } // namespace

    bool AreUsable(const LevelParameters &parameters)
    {
        const bool rises = parameters.lowDifficulty > 0.0 && parameters.highDifficulty > parameters.lowDifficulty;
        const bool levelsRise = parameters.lowLevel > 0.0 && parameters.highLevel > parameters.lowLevel;
        if (!rises || !levelsRise)
            return false;
        const double wanted = parameters.highLevel / parameters.lowLevel;
        return wanted > LevelRatio(parameters, SmallestBend) && wanted < LevelRatio(parameters, LargestBend);
    }

    bool AreUsable(const LevelScale &scale)
    {
        return scale.scale > 0.0 && scale.bend > 0.0;
    }

    double LevelScale::LevelOf(double difficulty) const
    {
        return scale * std::log1p(difficulty / bend);
    }

    LevelScale ScaleFor(const LevelParameters &parameters)
    {
        const double wanted = parameters.highLevel / parameters.lowLevel;
        double low = std::log(SmallestBend), high = std::log(LargestBend);
        for (int step = 0; step < Halvings; ++step)
        {
            const double middle = (low + high) / 2.0;
            if (LevelRatio(parameters, std::exp(middle)) < wanted)
                low = middle;
            else
                high = middle;
        }
        const double bend = std::exp((low + high) / 2.0);
        return {.scale = parameters.highLevel / std::log1p(parameters.highDifficulty / bend), .bend = bend};
    }
} // namespace rhythm_difficulty
