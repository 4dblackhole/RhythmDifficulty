#include "HandLoadTests.h"
#include "AgedLoads.h"
#include "HandLevels.h"
#include "LoadCurve.h"
#include <array>
#include <cstdio>
#include <random>
#include <utility>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    // The hits a hand that plays 70 ms apart is still loaded with, of any speed: the last one 100 gaps ago.
    std::vector<AgedHit> AgedHits(std::size_t count)
    {
        std::mt19937 random(static_cast<unsigned int>(count));
        std::uniform_real_distribution<double> gap(30.0, 900.0), gaps(0.5, 40.0), amount(1e10, 1e22);
        std::vector<AgedHit> hits;
        for (std::size_t index = 0; index < count; ++index)
            hits.push_back({static_cast<double>(index) * 70.0, gap(random), gaps(random), amount(random)});
        return hits;
    }

    // Four at once and one by one give the same number, not nearly the same: a chart is as hard on every processor.
    void BothWaysToAddTheAgedLoadsAreTheSame()
    {
        const LoadCurve curve{OneHandParameters{}};
        for (const std::size_t count : std::array<std::size_t, 9>{0, 1, 2, 3, 4, 5, 63, 64, 3300})
        {
            AgedLoads loads;
            double expected = 0.0;
            const double nowMs = static_cast<double>(count) * 70.0 + 90000.0;
            for (const auto &hit : AgedHits(count))
            {
                loads.Add(hit);
                const double age = (nowMs - hit.timeMs) / hit.ownGapMs;
                if (age >= OneHandParameters{}.longFatigueHits)
                    expected += hit.amount * curve.Long(age, hit.ownGaps).gained;
                else
                    expected += hit.amount * (ReadTable(curve.Table(), age + hit.ownGaps) - ReadTable(curve.Table(), age));
            }
            const double single = loads.LoadOneByOne(nowMs, curve.Table());
            CheckNear(single, expected, expected * 1e-12, "The loads of " + std::to_string(count) + " hits");
            Check(loads.LoadAt(nowMs, curve.Table()) == single, "The way taken here gives the same number.");
            if (AgedLoads::HasAvx2())
                Check(loads.LoadFourAtOnce(nowMs, curve.Table()) == single, "Four at once are the same number.");
            else
                std::puts("No AVX2 here: four at once is not tested.");
        }
    }

    // Only the hits with nothing left to give are dropped, and what the others load the hand with stays.
    void SpentHitsAreDropped()
    {
        const LoadCurve curve{OneHandParameters{}};
        AgedLoads loads;
        // Past the last point of the hits-speed graph, 2000 hits, a hit gives nothing more.
        loads.Add({.timeMs = 0.0, .ownGapMs = 100.0, .ownGaps = 1.0, .amount = 1.0});
        loads.Add({.timeMs = 1000.0, .ownGapMs = 300.0, .ownGaps = 1.0, .amount = 1.0});
        const double nowMs = 250000.0, before = loads.LoadAt(nowMs, curve.Table());
        loads.DropSpent(nowMs, curve.Table(), 1e-12);
        Check(loads.Count() == 1, "The first hit is spent, the second is not.");
        CheckNear(loads.LoadAt(nowMs, curve.Table()), before, 1e-15, "The load without the spent hit");
    }

    std::vector<HandMotion> Motions(std::size_t count, double gapMs)
    {
        std::vector<HandMotion> motions;
        for (std::size_t index = 0; index < count; ++index)
            motions.push_back({.time = FromMs(gapMs * static_cast<double>(index)), .finger = static_cast<int>(index / 2 % 2)});
        return motions;
    }

    // A hand is measured once and lent; another mash, another change factor or other motions are another hand.
    void AHandIsMeasuredOnce()
    {
        const OneHandParameters parameters;
        const HandCurves curves(parameters);
        HandLevels hands(curves);
        const auto &first = hands.Of(Motions(300, 90.0), parameters, {});
        const auto expected = MeasureMotions(Motions(300, 90.0), parameters);
        Check(first == expected, "The levels are those of MeasureMotions.");
        auto mashed = parameters, stick = parameters;
        mashed.mashWindowMs = 20.0;
        stick.changeFactor = 1.2;
        Check(hands.Of(Motions(300, 90.0), mashed, {}) == MeasureMotions(Motions(300, 90.0), mashed), "Another mash.");
        Check(hands.Of(Motions(300, 90.0), stick, {}) == MeasureMotions(Motions(300, 90.0), stick), "A stick.");
        Check(hands.Of(Motions(299, 90.0), parameters, {}) == MeasureMotions(Motions(299, 90.0), parameters), "Fewer motions.");
        Check(hands.Of(Motions(300, 91.0), parameters, {}) == MeasureMotions(Motions(300, 91.0), parameters), "Other times.");
        Check(&hands.Of(Motions(300, 90.0), parameters, {}) == &first, "The same hand again is lent.");
        Check(first == expected, "And stays as it was when other hands are added.");
    }
} // namespace

TestList HandLoadTests()
{
    return {{"BothWaysToAddTheAgedLoadsAreTheSame", BothWaysToAddTheAgedLoadsAreTheSame},
            {"SpentHitsAreDropped", SpentHitsAreDropped},
            {"AHandIsMeasuredOnce", AHandIsMeasuredOnce}};
}
