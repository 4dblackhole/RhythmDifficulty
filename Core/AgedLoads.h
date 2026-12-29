#pragma once
#include <cstddef>
#include <span>
#include <vector>

namespace rhythm_difficulty
{
    // A hit whose short load is over: only its long fatigue still loads the hand, and rests do not take from it.
    struct AgedHit
    {
        double timeMs{};
        // The gap of even hits at the hit's speed: what its age is measured in.
        double ownGapMs{};
        // How many of its own gaps the hit took.
        double ownGaps{};
        // Its speed to speedPower.
        double amount{};
    };

    // The aged hits of one hand, which are most of the hits a hand is measured with: every hit adds up what all of
    // them load it with. They are kept as one array per number so that four of them can be worked out at once.
    class AgedLoads
    {
      public:
        void Add(const AgedHit &hit);
        [[nodiscard]] std::size_t Count() const
        {
            return timesMs_.size();
        }

        // What the hits load the hand with at `nowMs`: each its amount times what the load curve, whose table is
        // `table` (LoadCurve::Table), gains over the gaps the hit took. Worked out with AVX2 where the processor
        // has it.
        [[nodiscard]] double LoadAt(double nowMs, std::span<const double> table) const;

        // The two ways LoadAt works it out. Both do the same steps in the same order and give the same value to the
        // last digit, so a chart is as hard on every processor. The second needs HasAvx2.
        [[nodiscard]] double LoadOneByOne(double nowMs, std::span<const double> table) const;
        [[nodiscard]] double LoadFourAtOnce(double nowMs, std::span<const double> table) const;
        [[nodiscard]] static bool HasAvx2();

        // Drops the hits that have no more than `negligible` left to give after `nowMs`.
        void DropSpent(double nowMs, std::span<const double> table, double negligible);

      private:
        // What hit `index` loads the hand with at `nowMs`.
        [[nodiscard]] double LoadOf(std::size_t index, double nowMs, std::span<const double> table) const;

        std::vector<double> timesMs_;
        std::vector<double> ownGapsMs_;
        std::vector<double> ownGaps_;
        std::vector<double> amounts_;
    };
} // namespace rhythm_difficulty
