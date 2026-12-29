#include "HandLoad.h"
#include "NoteTiming.h"
#include <algorithm>
#include <cmath>

namespace rhythm_difficulty
{
    namespace
    {
        // A hit whose load can no longer reach this share of the whole is dropped.
        constexpr double NegligibleShare = 1e-12;
        // The aged hits are looked through for those once in this many hits: a spent one that stays a little longer
        // costs less than looking every time.
        constexpr std::size_t HitsBetweenDrops = 32;
    } // namespace

    void HandLoad::AddLoad(Sums &sums, YoungHit &young, double age) const
    {
        const auto &hit = young.hit;
        const auto early = curves_.load.Short(age, hit.ownGaps), late = curves_.load.Long(age, hit.ownGaps);
        sums.shortLoad += hit.amount * young.kept * early.gained;
        sums.longFatigue += hit.amount * late.gained;
        young.left = hit.amount * (young.kept * early.left + late.left);
    }

    void HandLoad::AddYoung(Sums &sums, double nowMs, double gapMs)
    {
        std::size_t stay = 0;
        for (auto &young : young_)
        {
            const double age = (nowMs - young.hit.timeMs) / young.hit.ownGapMs;
            if (!curves_.load.HasShortLoad(age))
            {
                aged_.Add(young.hit);
                continue;
            }
            young.kept *= 1.0 - curves_.recovery.Share(gapMs / young.hit.ownGapMs);
            AddLoad(sums, young, age);
            young_[stay++] = young;
        }
        young_.resize(stay);
    }

    double HandLoad::AfterHit(double nowMs, double gapMs, const AddedHit &added)
    {
        Sums sums;
        AddYoung(sums, nowMs, gapMs);
        sums.longFatigue += aged_.LoadAt(nowMs, curves_.load.Table());
        if (added.speed > 0.0)
        {
            const double ownGapMs = added.takesWholeGap ? gapMs : EighthGapMsAtOneBpm / added.speed;
            young_.push_back({.hit = {.timeMs = nowMs,
                                      .ownGapMs = ownGapMs,
                                      .ownGaps = gapMs / ownGapMs,
                                      .amount = std::pow(added.speed, speedPower_)}});
            AddLoad(sums, young_.back(), 0.0);
        }
        const double negligible = (sums.shortLoad + sums.longFatigue) * NegligibleShare;
        std::erase_if(young_, [negligible](const YoungHit &young) { return young.left <= negligible; });
        if (++sinceDrop_ == HitsBetweenDrops)
        {
            aged_.DropSpent(nowMs, curves_.load.Table(), negligible);
            sinceDrop_ = 0;
        }
        return sums.shortLoad + std::min(sums.longFatigue, sums.shortLoad * curves_.load.LongLimit());
    }
} // namespace rhythm_difficulty
