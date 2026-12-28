#include "MonoBuzz.h"
#include "NoteTiming.h"
#include <cmath>
#include <numeric>

namespace rhythm_difficulty
{
    namespace
    {
        // The last hit of the run of one colour that starts at `first` inside `fast`.
        std::size_t LastOfColour(const std::vector<OneHandNote> &hits, const HitRange &fast, std::size_t first)
        {
            std::size_t last = first;
            while (last + 1 < fast.first + fast.count && hits[last + 1].finger == hits[first].finger)
                ++last;
            return last;
        }

        // Makes the motions of the run `first` to `last`, of which `strength` of the buzz counts. True when one of
        // them takes two or more hits.
        bool BuzzRun(BuzzPlan &plan, const std::vector<OneHandNote> &hits, std::size_t first, std::size_t last,
                     double widthMs, double strength)
        {
            bool buzzes = false;
            if (strength <= 0.0)
                return buzzes;
            for (std::size_t leader = first, index = first + 1; index <= last; ++index)
            {
                if (Milliseconds(hits[index].time) - Milliseconds(hits[leader].time) > widthMs)
                {
                    leader = index;
                    continue;
                }
                plan.leaders[index] = leader;
                buzzes = true;
            }
            for (std::size_t index = first; buzzes && index <= last; ++index)
                plan.strengths[index] = strength;
            return buzzes;
        }

        // Notes the hit after the run that ends at `last` when it comes too soon.
        void NoteUnrested(BuzzPlan &plan, const std::vector<OneHandNote> &hits, std::size_t last, double restMs)
        {
            if (last + 1 >= hits.size())
                return;
            if (Milliseconds(hits[last + 1].time) - Milliseconds(hits[last].time) < restMs)
                plan.unrested.push_back(last + 1);
        }
        // The S-curve of `window` at `hits` before it is stretched: a half at the middle length.
        double Likelihood(double hits, const BuzzWindow &window)
        {
            return 1.0 / (1.0 + std::exp(-(hits - window.midHits) / window.spreadHits));
        }
    } // namespace

    bool AreUsable(const BuzzWindow &window)
    {
        const bool rises = window.fromHits >= 0.0 && window.fullHits > window.fromHits;
        const bool reaches = window.widthMs >= 0.0 && window.restMs >= 0.0;
        return rises && reaches && window.spreadHits > 0.0;
    }

    double BuzzStrength(std::size_t hits, const BuzzWindow &window)
    {
        const auto count = static_cast<double>(hits);
        if (count <= window.fromHits)
            return 0.0;
        if (count >= window.fullHits)
            return 1.0;
        const double from = Likelihood(window.fromHits, window), full = Likelihood(window.fullHits, window);
        return (Likelihood(count, window) - from) / (full - from);
    }

    BuzzPlan PlanBuzzes(const std::vector<OneHandNote> &hits, const Tempo &tempo, const BuzzWindow &window)
    {
        BuzzPlan plan;
        plan.leaders.resize(hits.size());
        std::iota(plan.leaders.begin(), plan.leaders.end(), std::size_t{0});
        plan.strengths.assign(hits.size(), 0.0);
        if (window.widthMs <= 0.0)
            return plan;
        for (const auto &fast : tempo.fastRuns)
        {
            for (std::size_t first = fast.first; first < fast.first + fast.count;)
            {
                const std::size_t last = LastOfColour(hits, fast, first);
                if (BuzzRun(plan, hits, first, last, window.widthMs, BuzzStrength(last - first + 1, window)))
                {
                    plan.buzzes = true;
                    NoteUnrested(plan, hits, last, window.restMs);
                }
                first = last + 1;
            }
        }
        return plan;
    }
} // namespace rhythm_difficulty
