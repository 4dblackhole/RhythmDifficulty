#pragma once
#include "OneHandDifficulty.h"
#include "PlayStyle.h"
#include <cstddef>
#include <vector>

namespace rhythm_difficulty
{
    // Mono buzz (모노버즈): every means of playing fast hits of one colour that cannot be told apart by the hand
    // (rake tapping, a stick thrown at the drum and left to bounce). Hits of one colour inside fast notes that all
    // lie within the judgement window are taken with one motion, so the physical side counts them as one hit.
    struct BuzzWindow
    {
        // The hits of one motion lie no farther apart than this, first to last. 0: nothing is buzzed.
        double widthMs{};
        // The hit after a buzzed run is measured without buzzing when it comes sooner than this after the run's
        // last hit: the hand has had no time to come back from the buzz.
        double restMs{};
        // How much of the buzz counts by the length of the run of one colour, read as how likely the player is to
        // buzz a run that long: nothing up to `fromHits` hits, all of it from `fullHits` on, and between them an
        // S-curve, 1 / (1 + exp(-(hits - midHits) / spreadHits)) stretched to go from 0 to 1 over the two lengths.
        // It grows slowly at first, fastest at `midHits` and slowly again; a smaller `spreadHits` turns sharper.
        double fromHits{7.0};
        double fullHits{31.0};
        double midHits{17.0};
        double spreadHits{3.0};
    };

    // False when the lengths do not rise or the spread is not above 0.
    [[nodiscard]] bool AreUsable(const BuzzWindow &window);

    // The share of the buzz that counts in a run of `hits` hits of one colour, 0 to 1.
    [[nodiscard]] double BuzzStrength(std::size_t hits, const BuzzWindow &window);

    struct BuzzPlan
    {
        // For every hit the hit that stands for it: the first hit of its motion, itself when it is not buzzed.
        std::vector<std::size_t> leaders;
        // For every hit the share of the buzz that counts there: that of its run, 0 outside buzzed runs.
        std::vector<double> strengths;
        // The hits right after a buzzed run that come too soon after it.
        std::vector<std::size_t> unrested;
        // True when some motion takes two or more hits.
        bool buzzes{};
    };

    // The motions are made from the first hit of every run of one colour inside the fast notes of `tempo` on, each
    // taking as many hits as lie within the window. A run too short for any of the buzz to count is not buzzed.
    // `tempo` must be the tempo of `hits` and `window` usable.
    [[nodiscard]] BuzzPlan PlanBuzzes(const std::vector<OneHandNote> &hits, const Tempo &tempo, const BuzzWindow &window);
} // namespace rhythm_difficulty
