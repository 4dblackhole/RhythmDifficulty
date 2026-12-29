#include "HandLevels.h"
#include <algorithm>
#include <utility>

namespace rhythm_difficulty
{
    const std::vector<double> &HandLevels::Of(std::vector<HandMotion> motions, const OneHandParameters &parameters,
                                              const std::stop_token &stop)
    {
        const auto isSame = [&](const Hand &hand) {
            const bool sameNumbers =
                hand.mashWindowMs == parameters.mashWindowMs && hand.changeFactor == parameters.changeFactor;
            return sameNumbers && hand.motions == motions;
        };
        if (const auto known = std::ranges::find_if(hands_, isSame); known != hands_.end())
            return known->levels;
        auto levels = MeasureMotions(motions, parameters, curves_, stop);
        hands_.push_back({.mashWindowMs = parameters.mashWindowMs,
                          .changeFactor = parameters.changeFactor,
                          .motions = std::move(motions),
                          .levels = std::move(levels)});
        return hands_.back().levels;
    }
} // namespace rhythm_difficulty
