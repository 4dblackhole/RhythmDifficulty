#pragma once
#include "AgedLoads.h"
#include "LoadCurve.h"
#include <cstddef>
#include <vector>

namespace rhythm_difficulty
{
    // A hit to add to a hand: its speed (0 adds nothing), and the gap of even hits its load is measured
    // against. That is the gap of even hits at its speed, except for a double stroke, which takes the whole gap
    // since the hand's motion before it: its weight is what it costs, not a shorter gap with a rest after it,
    // so a stream of double strokes at the BPM they reach is exactly the level it is named for.
    struct AddedHit
    {
        double speed{};
        bool takesWholeGap{};
    };

    // What the hits of one hand load it with, hit after hit. `curves` must outlive it.
    class HandLoad
    {
      public:
        HandLoad(const HandCurves &curves, double speedPower) : curves_(curves), speedPower_(speedPower)
        {
        }

        // Lets `gapMs` pass up to `nowMs` and then adds `added`. Returns the load right after the hit. Each earlier
        // hit loads the hand by what the load curve gains over the gaps it took, at its age in its own gaps; the gap
        // takes its recovered share from the short load of the hits whose own gap is shorter.
        [[nodiscard]] double AfterHit(double nowMs, double gapMs, const AddedHit &added);

      private:
        // A hit that still has a short load.
        struct YoungHit
        {
            AgedHit hit;
            // The share of its short load that rests have left.
            double kept{1.0};
            // What it still has to give after the last hit, short load and long fatigue: nothing worth keeping it
            // for when that is negligible.
            double left{};
        };

        // The load of all hits right after one of them.
        struct Sums
        {
            double shortLoad{};
            double longFatigue{};
        };

        // Adds what `young` loads the hand by at `age` of its own gaps, and notes what it still has to give.
        void AddLoad(Sums &sums, YoungHit &young, double age) const;
        // Adds the hits that still have a short load after a gap of `gapMs`; the others go to the aged ones.
        void AddYoung(Sums &sums, double nowMs, double gapMs);

        const HandCurves &curves_;
        double speedPower_;
        std::vector<YoungHit> young_;
        AgedLoads aged_;
        // The hits since the aged ones were last looked through for spent ones.
        std::size_t sinceDrop_{};
    };
} // namespace rhythm_difficulty
