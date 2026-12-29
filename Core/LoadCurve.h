#pragma once
#include "OneHandParameters.h"
#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

namespace rhythm_difficulty
{
    // The value at `gaps` of a table that holds one value per whole number of gaps, its last one twice: between two
    // of them it changes evenly, and past the last it stays.
    [[nodiscard]] inline double ReadTable(std::span<const double> table, double gaps)
    {
        const double reached = std::min(gaps, static_cast<double>(table.size() - 2));
        const auto whole = static_cast<std::size_t>(reached);
        return table[whole] + (table[whole + 1] - table[whole]) * (reached - static_cast<double>(whole));
    }

    // How much of a hit's load is on the hand while even hits go on, by the gaps played since: read off the
    // hits-speed graph so that an even jack of any length comes out at the graph's speed. 1 at LevelHits hits.
    // The load gained up to longFatigueHits gaps is the short load, which rests take away; what is gained
    // later is the long fatigue.
    class LoadCurve
    {
      public:
        // `parameters` must be usable.
        explicit LoadCurve(const OneHandParameters &parameters);

        // What a hit that took `ownGaps` gaps loads the hand by at `age` gaps: what it gains there, and what it
        // still has to give from that age on.
        struct Load
        {
            double gained{};
            double left{};
        };

        // The short load. Nothing from longFatigueHits gaps on: what is gained later is the long fatigue.
        [[nodiscard]] Load Short(double age, double ownGaps) const;
        // The long fatigue. Nothing gained up to longFatigueHits gaps, where all of it is still left.
        [[nodiscard]] Load Long(double age, double ownGaps) const;

        // True while rests still take from the hit's short load.
        [[nodiscard]] bool HasShortLoad(double age) const
        {
            return age < longFrom_;
        }

        // The most the long fatigue counts for, as a multiple of the short load: what an endless even jack ends at.
        [[nodiscard]] double LongLimit() const
        {
            return (table_.back() - atLongFrom_) / atLongFrom_;
        }

        // The load at every whole number of gaps, for ReadTable.
        [[nodiscard]] std::span<const double> Table() const
        {
            return table_;
        }

      private:
        std::vector<double> table_;
        double longFrom_;
        // The load at longFatigueHits gaps: where the short load ends and the long fatigue starts.
        double atLongFrom_{};
    };

    // The recovery graph with the logarithms it is read by.
    class RecoveryCurve
    {
      public:
        // `parameters` must be usable.
        explicit RecoveryCurve(const OneHandParameters &parameters);

        // The share of a load that a gap `multiple` times the load's own gap takes away at once.
        [[nodiscard]] double Share(double multiple) const;

      private:
        struct Point
        {
            double multiple{};
            // The logarithm of the share that is left.
            double left{};
        };
        // From the point where nothing is taken on.
        std::vector<Point> points_;
    };

    // The graphs a hand is measured with. They are the same for every mash window, so they are made once.
    struct HandCurves
    {
        explicit HandCurves(const OneHandParameters &parameters) : load(parameters), recovery(parameters)
        {
        }

        LoadCurve load;
        RecoveryCurve recovery;
    };
} // namespace rhythm_difficulty
