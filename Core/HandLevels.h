#pragma once
#include "OneHandDifficulty.h"
#include <deque>
#include <optional>
#include <stop_token>
#include <vector>

namespace rhythm_difficulty
{
    // The levels of the hands the ways of playing one chart are made of. Many ways of playing give a hand the same
    // motions, so every hand is measured once and lent from then on. `curves` must outlive it.
    class HandLevels
    {
      public:
        explicit HandLevels(const HandCurves &curves) : curves_(curves)
        {
        }

        // MeasureMotions of `motions`. The parameters of all calls may differ in the mash window and the change factor
        // only; the graphs are those of the curves. The levels live as long as this does.
        [[nodiscard]] const std::vector<double> &Of(std::vector<HandMotion> motions, const OneHandParameters &parameters,
                                                    const std::stop_token &stop);

      private:
        struct Hand
        {
            double mashWindowMs{};
            std::optional<double> changeFactor;
            std::vector<HandMotion> motions;
            std::vector<double> levels;
        };

        const HandCurves &curves_;
        // A deque: the levels that are lent stay where they are when another hand is added.
        std::deque<Hand> hands_;
    };
} // namespace rhythm_difficulty
