#include "OneHandDifficulty.h"
#include "HandLoad.h"
#include "NoteTiming.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace rhythm_difficulty
{
    namespace
    {
        // Moving hits inside the mash window stops after this many passes or when no hit moved this far.
        constexpr std::size_t SpreadPassLimit = 500;
        constexpr double SpreadSettledMs = 0.01;
        // Two hits may each move by the mash window, so together they close this many windows of their gap.
        constexpr double MashedHitsOfSlide = 2.0;
        // The hits-speed graph starts at two hits: one gap.
        constexpr double FewestHits = 2.0;
        // Where every recovery graph starts: a gap as long as the load's own gap takes nothing.
        constexpr RecoveryPoint NoRecovery{.multiple = 1.0, .share = 0.0};

        // True when each point is at a larger multiple than the one before and takes no less, and never all.
        bool IsRising(const std::vector<RecoveryPoint> &points)
        {
            RecoveryPoint previous = NoRecovery;
            for (const auto &point : points)
            {
                const bool later = point.multiple > previous.multiple;
                if (!later || point.share < previous.share || point.share >= 1.0)
                    return false;
                previous = point;
            }
            return true;
        }

        // True when each point is at more hits than the one before and no faster, from two hits on.
        bool IsFalling(const std::vector<HeldSpeedPoint> &points)
        {
            if (points.empty() || points.front().hits < FewestHits || points.back().bpm <= 0.0)
                return false;
            for (std::size_t index = 1; index < points.size(); ++index)
            {
                if (points[index].hits <= points[index - 1].hits || points[index].bpm > points[index - 1].bpm)
                    return false;
            }
            return true;
        }

        // The speed of the hits-speed graph at `hits`, before it is taken relative to the speed at LevelHits.
        double GraphSpeed(double hits, const std::vector<HeldSpeedPoint> &points)
        {
            if (points.size() == 1 || hits >= points.back().hits)
                return points.back().bpm;
            std::size_t to = 1;
            while (to + 1 < points.size() && hits > points[to].hits)
                ++to;
            const auto &from = points[to - 1];
            const double fromGaps = std::log(from.hits - 1.0), toGaps = std::log(points[to].hits - 1.0);
            const double reach = (std::log(hits - 1.0) - fromGaps) / (toGaps - fromGaps);
            return from.bpm * std::pow(points[to].bpm / from.bpm, reach);
        }

        std::optional<int> FingerOf(int keyType)
        {
            if (keyType == taiko_key::Don || keyType == taiko_key::BigDon)
                return IndexFinger;
            if (keyType == taiko_key::Kat || keyType == taiko_key::BigKat)
                return MiddleFinger;
            return std::nullopt;
        }

        // The hit times of one hand moved by up to `window` so that the gaps are as even as they can be:
        // the ends move outward, every hit between settles midway between its neighbours.
        std::vector<double> SpreadTimes(const std::vector<double> &times, double window)
        {
            if (window <= 0.0 || times.size() < 2)
                return times;
            auto spread = times;
            spread.front() -= window;
            spread.back() += window;
            for (std::size_t pass = 0; pass < SpreadPassLimit; ++pass)
            {
                double farthest = 0.0;
                for (std::size_t index = 1; index + 1 < spread.size(); ++index)
                {
                    const double midway = (spread[index - 1] + spread[index + 1]) / 2.0;
                    const double moved = std::clamp(midway, times[index] - window, times[index] + window);
                    farthest = std::max(farthest, std::abs(moved - spread[index]));
                    spread[index] = moved;
                }
                if (farthest < SpreadSettledMs)
                    break;
            }
            return spread;
        }

        double SpeedOfGap(double gapMs)
        {
            return EighthGapMsAtOneBpm / std::max(gapMs, ShortestGapMs);
        }

        // The share of a jack that rolling onto the other finger takes, by how much of the roll's gap in the chart
        // the mash window covers: the exact share when it covers none, the slide factor when it covers all.
        double SlideShare(double chartGapMs, const OneHandParameters &parameters)
        {
            const double mashed = MashedShare(chartGapMs, parameters);
            return parameters.exactSlideFactor + (parameters.slideFactor - parameters.exactSlideFactor) * mashed;
        }

        // True when the motion hits another key than the hand's motion before it. A double stroke over both
        // colours has no key of its own and changes nothing.
        bool ChangesKey(const HandMotion &previous, const HandMotion &motion)
        {
            if (!previous.finger || !motion.finger)
                return false;
            return *previous.finger != *motion.finger;
        }

        // The times of the hand's last single hit with each finger, for the finger's return. A double stroke
        // uses both fingers and so forgets them.
        using FingerTimes = std::array<std::optional<double>, OneHandFingerCount>;

        // Two motions of a hand, one right after the other.
        struct MotionPair
        {
            const HandMotion &previous;
            const HandMotion &motion;
        };

        // ReturnSpeed of the later motion at `nowMs`, by when its finger last hit alone; 0 when it has not yet.
        double ReturnOf(const FingerTimes &previousOfFinger, const MotionPair &pair, double nowMs,
                        const OneHandParameters &parameters)
        {
            if (!pair.motion.finger)
                return 0.0;
            const auto &own = previousOfFinger[static_cast<std::size_t>(*pair.motion.finger)];
            return own ? ReturnSpeed(pair.previous, pair.motion, nowMs - *own, parameters) : 0.0;
        }

        // One hand plays every motion: MotionSpeed, or the finger's return when that is larger.
        std::vector<double> MotionSpeeds(const std::vector<HandMotion> &motions, const std::vector<double> &timesMs,
                                         const OneHandParameters &parameters)
        {
            std::vector<double> speeds(motions.size(), 0.0);
            FingerTimes previousOfFinger;
            for (std::size_t index = 0; index < motions.size(); ++index)
            {
                const auto &motion = motions[index];
                if (index > 0)
                {
                    const auto &previous = motions[index - 1];
                    const double speed = MotionSpeed(previous, motion, timesMs[index] - timesMs[index - 1], parameters);
                    speeds[index] = std::max(speed, ReturnOf(previousOfFinger, {previous, motion}, timesMs[index], parameters));
                }
                if (motion.strokeWeight || !motion.finger)
                    previousOfFinger = {};
                else
                    previousOfFinger[static_cast<std::size_t>(*motion.finger)] = timesMs[index];
            }
            return speeds;
        }

        // Every note as one hit of its own key.
        std::vector<HandMotion> SingleHits(const std::vector<OneHandNote> &notes)
        {
            std::vector<HandMotion> motions;
            motions.reserve(notes.size());
            for (const auto &note : notes)
                motions.push_back({.time = note.time, .finger = note.finger});
            return motions;
        }

        // One finger plays every hit of these times.
        std::vector<double> JackSpeeds(const std::vector<double> &timesMs)
        {
            std::vector<double> speeds(timesMs.size(), 0.0);
            for (std::size_t index = 1; index < timesMs.size(); ++index)
                speeds[index] = SpeedOfGap(timesMs[index] - timesMs[index - 1]);
            return speeds;
        }

        // What a hand is measured with: the graphs of the numbers, and what may end the measuring early.
        struct Measuring
        {
            const HandCurves &curves;
            const OneHandParameters &parameters;
            const std::stop_token &stop;
        };

        // The stop token is looked at once in this many hits: a hit weighs the hits before it that still load the
        // hand, up to a few thousand, so this many take a few milliseconds at most.
        constexpr std::size_t StopCheckHits = 256;

        // The level at each hit of one hand: the level of the player for whom the load at that hit is the limit.
        // 0 for the first hit.
        // `strokes` names the hits that are double strokes; empty when none is.
        std::vector<double> Levels(const std::vector<double> &timesMs, const std::vector<double> &speeds,
                                   const Measuring &measuring, const std::vector<bool> &strokes = {})
        {
            const auto &[curves, parameters, stop] = measuring;
            HandLoad hand(curves, parameters.speedPower);
            std::vector<double> levels(timesMs.size(), 0.0);
            for (std::size_t index = 1; index < timesMs.size(); ++index)
            {
                if (index % StopCheckHits == 0 && stop.stop_requested())
                    break;
                const double gap = std::max(timesMs[index] - timesMs[index - 1], ShortestGapMs);
                const AddedHit added{.speed = speeds[index], .takesWholeGap = !strokes.empty() && strokes[index]};
                levels[index] = std::pow(hand.AfterHit(timesMs[index], gap, added), 1.0 / parameters.speedPower);
            }
            return levels;
        }

        void FillOneHand(OneHandResult &result, const Measuring &measuring)
        {
            const auto &parameters = measuring.parameters;
            std::vector<double> timesMs;
            for (const auto &note : result.notes)
                timesMs.push_back(Milliseconds(note.time));
            timesMs = SpreadTimes(timesMs, parameters.mashWindowMs);
            const auto speeds = MotionSpeeds(SingleHits(result.notes), timesMs, parameters);
            const auto levels = Levels(timesMs, speeds, measuring);
            std::size_t peak = 0;
            for (std::size_t index = 0; index < result.notes.size(); ++index)
            {
                result.notes[index].oneHandSpeed = speeds[index];
                result.notes[index].level = levels[index];
                if (levels[index] > levels[peak])
                    peak = index;
            }
            result.peakNote = peak;
            result.peakLevel = levels[peak];
            if (result.peakLevel <= 0.0)
                return;
            for (auto &note : result.notes)
                note.usedAtPeak = std::pow(note.level / result.peakLevel, parameters.speedPower);
        }

        void FillPerColour(OneHandResult &result, int finger, const Measuring &measuring)
        {
            const auto &parameters = measuring.parameters;
            std::vector<std::size_t> hits;
            std::vector<double> timesMs;
            for (std::size_t index = 0; index < result.notes.size(); ++index)
            {
                if (result.notes[index].finger != finger)
                    continue;
                hits.push_back(index);
                timesMs.push_back(Milliseconds(result.notes[index].time));
            }
            timesMs = SpreadTimes(timesMs, parameters.mashWindowMs);
            const auto speeds = JackSpeeds(timesMs);
            const auto levels = Levels(timesMs, speeds, measuring);
            for (std::size_t index = 0; index < hits.size(); ++index)
            {
                result.notes[hits[index]].perColourSpeed = speeds[index];
                result.notes[hits[index]].perColourLevel = levels[index];
                result.perColourPeakLevel = std::max(result.perColourPeakLevel, levels[index]);
            }
        }
        // The notes `hand` takes when the hands take every note in turn, measured the way one hand playing only
        // them is. Level is proportional to speed, so the stream factor scales both. The hands count as equal
        // here: the off-hand factor belongs to the step that settles which hand a way of playing gives each note.
        void FillAlternatingHand(OneHandResult &result, int hand, const Measuring &measuring)
        {
            const auto &parameters = measuring.parameters;
            std::vector<std::size_t> hits;
            std::vector<OneHandNote> notes;
            std::vector<double> timesMs;
            for (std::size_t index = static_cast<std::size_t>(hand); index < result.notes.size(); index += HandCount)
            {
                hits.push_back(index);
                notes.push_back(result.notes[index]);
                timesMs.push_back(Milliseconds(result.notes[index].time));
            }
            timesMs = SpreadTimes(timesMs, parameters.mashWindowMs);
            const auto speeds = MotionSpeeds(SingleHits(notes), timesMs, parameters);
            const auto levels = Levels(timesMs, speeds, measuring);
            for (std::size_t index = 0; index < hits.size(); ++index)
            {
                auto &note = result.notes[hits[index]];
                note.alternatingHand = hand;
                note.alternatingSpeed = speeds[index] * parameters.streamFactor;
                note.alternatingLevel = levels[index] * parameters.streamFactor;
                result.alternatingPeakLevel = std::max(result.alternatingPeakLevel, note.alternatingLevel);
            }
        }
    } // namespace

    std::vector<OneHandNote> HitsOf(const ChartInput &chart)
    {
        std::vector<OneHandNote> notes;
        for (std::size_t index = 0; index < chart.notes.size(); ++index)
        {
            if (const auto finger = FingerOf(chart.notes[index].keyType))
                notes.push_back({.chartIndex = index, .time = chart.notes[index].time, .finger = *finger});
        }
        return notes;
    }

    bool AreUsable(const OneHandParameters &parameters)
    {
        const bool shape = parameters.speedPower > 0.0 && IsFalling(parameters.heldSpeed);
        const bool endurance = parameters.longFatigueHits >= 1.0;
        const bool slides = parameters.slideFactor >= 0.0 && parameters.exactSlideFactor >= 0.0;
        const bool changes = parameters.changeFactor.value_or(1.0) > 0.0 && parameters.doubleStrokeChangeFactor > 0.0;
        const bool fingers = parameters.trillFactor > 0.0 && slides && changes;
        const bool hand = fingers && parameters.mashWindowMs >= 0.0;
        const bool hands = parameters.streamFactor > 0.0 && parameters.offHandFactor > 0.0;
        const bool load = shape && endurance && IsRising(parameters.recovery);
        return load && hand && hands;
    }

    double MashedShare(double gapMs, const OneHandParameters &parameters)
    {
        const double covered = MashedHitsOfSlide * parameters.mashWindowMs / std::max(gapMs, ShortestGapMs);
        return std::min(covered, 1.0);
    }

    double MotionSpeed(const HandMotion &previous, const HandMotion &motion, double playedGapMs,
                       const OneHandParameters &parameters)
    {
        const double speed = SpeedOfGap(playedGapMs);
        const bool changes = ChangesKey(previous, motion);
        if (previous.strokeWeight || motion.strokeWeight)
            return speed * motion.strokeWeight.value_or(1.0) * (changes ? parameters.doubleStrokeChangeFactor : 1.0);
        if (!changes)
            return speed;
        if (parameters.changeFactor)
            return speed * *parameters.changeFactor;
        return speed * SlideShare(Milliseconds(motion.time) - Milliseconds(previous.time), parameters);
    }

    double ReturnSpeed(const HandMotion &previous, const HandMotion &motion, double sinceOwnMs,
                       const OneHandParameters &parameters)
    {
        const bool strokes = previous.strokeWeight || motion.strokeWeight;
        if (strokes || parameters.changeFactor || !ChangesKey(previous, motion))
            return 0.0;
        return SpeedOfGap(sinceOwnMs) * parameters.trillFactor;
    }

    std::vector<double> MeasureMotions(const std::vector<HandMotion> &motions, const OneHandParameters &parameters,
                                       const HandCurves &curves, const std::stop_token &stop)
    {
        std::vector<double> timesMs;
        std::vector<bool> strokes;
        timesMs.reserve(motions.size());
        for (const auto &motion : motions)
        {
            timesMs.push_back(Milliseconds(motion.time));
            strokes.push_back(motion.strokeWeight.has_value());
        }
        timesMs = SpreadTimes(timesMs, parameters.mashWindowMs);
        return Levels(timesMs, MotionSpeeds(motions, timesMs, parameters), {curves, parameters, stop}, strokes);
    }

    std::vector<double> MeasureMotions(const std::vector<HandMotion> &motions, const OneHandParameters &parameters,
                                       const std::stop_token &stop)
    {
        return MeasureMotions(motions, parameters, HandCurves(parameters), stop);
    }

    OneHandResult MeasureOneHand(const ChartInput &chart, const OneHandParameters &parameters,
                                 const std::stop_token &stop)
    {
        OneHandResult result;
        result.notes = HitsOf(chart);
        if (result.notes.empty())
            return result;
        const HandCurves curves(parameters);
        const Measuring measuring{curves, parameters, stop};
        FillOneHand(result, measuring);
        for (int finger = 0; finger < OneHandFingerCount; ++finger)
            FillPerColour(result, finger, measuring);
        for (int hand = 0; hand < HandCount; ++hand)
            FillAlternatingHand(result, hand, measuring);
        return result;
    }

    double HeldRatio(double hits, const OneHandParameters &parameters)
    {
        const auto &points = parameters.heldSpeed;
        return GraphSpeed(hits, points) / GraphSpeed(static_cast<double>(LevelHits), points);
    }

    double HeldSpeed(double level, std::size_t hits, const OneHandParameters &parameters)
    {
        return level * HeldRatio(static_cast<double>(hits), parameters);
    }
} // namespace rhythm_difficulty
