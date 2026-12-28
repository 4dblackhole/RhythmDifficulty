#include "PlayStyle.h"
#include "NoteTiming.h"
#include <algorithm>
#include <array>
#include <limits>

namespace rhythm_difficulty
{
    namespace
    {
        constexpr double MsPerMinute = 60000.0;
        // An 8th note is half a beat.
        constexpr double EighthsPerBeat = 2.0;
        // A stretch of fast notes, or of notes in turn, has at least this many hits.
        constexpr std::size_t LeastStretchHits = 2;

        bool IsSameGap(double first, double second, double sameGapRatio)
        {
            return std::max(first, second) <= std::min(first, second) * sameGapRatio;
        }

        // The fast gap among `gapsMs`, which are sorted: the shortest gap that comes often. Gaps within the same-gap
        // ratio of the shortest of a group count as one gap. The first group, from the shortest gaps up, that holds
        // at least the common share of all gaps is taken (its middle value), and the largest group when none holds
        // that much. 0 when there are no gaps.
        double FastGapMs(const std::vector<double> &gapsMs, const TempoParameters &parameters, double sameGapRatio)
        {
            const std::size_t count = gapsMs.size();
            std::size_t first = 0, mostCount = 0;
            double mostMs = 0.0;
            for (std::size_t end = 1; end <= count; ++end)
            {
                if (end < count && gapsMs[end] <= gapsMs[first] * sameGapRatio)
                    continue;
                const std::size_t groupCount = end - first;
                const double middleMs = gapsMs[(first + end - 1) / 2];
                if (static_cast<double>(groupCount) >= parameters.commonShare * static_cast<double>(count))
                    return middleMs;
                if (groupCount > mostCount)
                {
                    mostCount = groupCount;
                    mostMs = middleMs;
                }
                first = end;
            }
            return mostMs;
        }

        // The gaps before hits [first, end) that are longer than nothing, sorted.
        std::vector<double> SortedGaps(const std::vector<double> &gapsMs, std::size_t first, std::size_t end)
        {
            std::vector<double> sorted;
            for (std::size_t index = first; index < end; ++index)
            {
                if (gapsMs[index] > 0.0)
                    sorted.push_back(gapsMs[index]);
            }
            std::sort(sorted.begin(), sorted.end());
            return sorted;
        }

        // The beat gap at every hit: the fast gap among the hits within the window before and after it, times
        // `beatTimes`, and never longer than the 8th-note gap of `slowestBeatBpm`.
        std::vector<double> BeatGapsMs(const std::vector<double> &timesMs, const std::vector<double> &gapsMs,
                                       const TempoParameters &parameters, double sameGapRatio)
        {
            const std::size_t count = timesMs.size();
            const double longestMs = MsPerMinute / parameters.slowestBeatBpm / EighthsPerBeat;
            std::vector<double> beatGapsMs(count);
            std::size_t first = 1, end = 1;
            for (std::size_t index = 0; index < count; ++index)
            {
                while (first < count && timesMs[first] < timesMs[index] - parameters.windowMs)
                    ++first;
                while (end < count && timesMs[end] <= timesMs[index] + parameters.windowMs)
                    ++end;
                const double fastMs = FastGapMs(SortedGaps(gapsMs, first, end), parameters, sameGapRatio);
                beatGapsMs[index] = std::min(fastMs * parameters.beatTimes, longestMs);
            }
            return beatGapsMs;
        }

        // Whether a gap as long as its limit still goes on a stretch.
        enum class AtLimit
        {
            Ends,
            GoesOn,
        };

        // Stretches of LeastStretchHits or more hits, each closer to the hit before it than its limit.
        std::vector<HitRange> RunsWithin(const std::vector<double> &gapsMs, const std::vector<double> &limitsMs,
                                         AtLimit atLimit)
        {
            std::vector<HitRange> runs;
            for (std::size_t index = 0; index < gapsMs.size(); ++index)
            {
                const bool isUnder = gapsMs[index] < limitsMs[index];
                const bool isAt = atLimit == AtLimit::GoesOn && gapsMs[index] == limitsMs[index];
                if (index > 0 && (isUnder || isAt))
                {
                    ++runs.back().count;
                    continue;
                }
                runs.push_back({.first = index, .count = 1});
            }
            std::erase_if(runs, [](const HitRange &run) { return run.count < LeastStretchHits; });
            return runs;
        }

        // The gaps under which a hit goes on fast notes, and up to which it goes on notes in turn: the beat gap
        // over and times the same-gap ratio, since a gap that is the same gap as the beat gap is the beat gap.
        // `strokeBeatMs` is the same for a player of double strokes, whose beat gap is `strokeBeatTimes` beat gaps.
        struct Limits
        {
            std::vector<double> fastMs;
            std::vector<double> beatMs;
            std::vector<double> strokeBeatMs;
        };

        Limits LimitsOf(const std::vector<double> &beatGapsMs, double sameGapRatio, double strokeBeatTimes)
        {
            Limits limits;
            for (const double beatMs : beatGapsMs)
            {
                limits.fastMs.push_back(beatMs / sameGapRatio);
                limits.beatMs.push_back(beatMs * sameGapRatio);
                limits.strokeBeatMs.push_back(beatMs * strokeBeatTimes * sameGapRatio);
            }
            return limits;
        }

        // The shorter of the gaps on either side of hit `index` inside `run`: the gap the hit belongs to.
        double OwnGapMs(const Tempo &tempo, const HitRange &run, std::size_t index)
        {
            double ownMs = std::numeric_limits<double>::infinity();
            if (index > run.first)
                ownMs = tempo.gapsMs[index];
            if (index + 1 < run.first + run.count)
                ownMs = std::min(ownMs, tempo.gapsMs[index + 1]);
            return ownMs;
        }

        // True when hit `index` of `run` (not its first) comes at the same gap as the hit before it: the gap
        // between them is the gap of both.
        bool Follows(const Tempo &tempo, const HitRange &run, std::size_t index)
        {
            const double gapMs = tempo.gapsMs[index];
            return IsSameGap(gapMs, OwnGapMs(tempo, run, index - 1), tempo.sameGapRatio) &&
                   IsSameGap(gapMs, OwnGapMs(tempo, run, index), tempo.sameGapRatio);
        }

        // `run` cut where the gap changes: hits at one gap make a stretch, and a hit between two gaps goes with the
        // shorter one, as in the passages of the reading. A stretch may be one hit.
        void AppendEvenStretches(std::vector<HitRange> &stretches, const Tempo &tempo, const HitRange &run)
        {
            for (std::size_t index = run.first; index < run.first + run.count; ++index)
            {
                if (index > run.first && Follows(tempo, run, index))
                {
                    ++stretches.back().count;
                    continue;
                }
                stretches.push_back({.first = index, .count = 1});
            }
        }

        // 혹사2, 롤링2, kkdd2: both hands in turn, or the roll, through the fast notes, whatever their gaps.
        std::vector<HitRange> FastStretches(const Tempo &tempo)
        {
            return tempo.fastRuns;
        }

        // 혹사1 (a weak off hand), 롤링1, kkdd1: both hands in turn, or the roll, only while the fast notes keep one
        // gap. Where the gap changes the stretch starts anew, so the starting hand (or finger) hits twice in a row
        // there, across the longer gap.
        std::vector<HitRange> EvenFastStretches(const Tempo &tempo)
        {
            std::vector<HitRange> stretches;
            for (const auto &run : tempo.fastRuns)
                AppendEvenStretches(stretches, tempo, run);
            return stretches;
        }

        // 부분양타: both hands in turn up to the beat gap, starting anew after a longer gap to keep the beat.
        std::vector<HitRange> BeatStretches(const Tempo &tempo)
        {
            return tempo.beatRuns;
        }

        // 롤처리: the strokes go to both hands in turn up to the beat gap of a player of double strokes, starting
        // anew after a longer gap.
        std::vector<HitRange> StrokeBeatStretches(const Tempo &tempo)
        {
            return tempo.strokeBeatRuns;
        }

        // 완전양타: both hands in turn through the whole chart, never starting anew.
        std::vector<HitRange> WholeChart(const Tempo &tempo)
        {
            if (tempo.gapsMs.empty())
                return {};
            return {{.first = 0, .count = tempo.gapsMs.size()}};
        }

        int OtherHandAfter(int first, std::size_t steps)
        {
            return static_cast<int>((static_cast<std::size_t>(first) + steps) % HandCount);
        }

        // 롤링: the hands take turns through the run, from the hand the run's first hit has.
        void RollHands(HandPlan &plan, const HitRange &run)
        {
            const int first = plan.startHands[run.first];
            for (std::size_t index = run.first; index < run.first + run.count; ++index)
                plan.hands[index] = OtherHandAfter(first, index - run.first);
        }

        // kkdd: the two fingers of the run's hand take turns, from the index finger.
        void RollFingers(HandPlan &plan, const HitRange &run)
        {
            for (std::size_t index = run.first; index < run.first + run.count; ++index)
                plan.fingers[index] = static_cast<int>((index - run.first) % OneHandFingerCount);
        }

        // The ways of playing. One hand / per colour is who takes a note that is not played in turn; the rest says
        // what is rolled or played in turn.
        constexpr std::array Styles{
            PlayStyle{.name = "원핸드"},
            PlayStyle{.name = "분업원핸드", .handsByColour = true},
            PlayStyle{.name = "롤링1", .roll = RollHands, .rollStretches = EvenFastStretches},
            PlayStyle{.name = "분업롤링1", .handsByColour = true, .roll = RollHands, .rollStretches = EvenFastStretches},
            PlayStyle{.name = "kkdd1",
                      .handsByColour = true,
                      .fingersByColour = false,
                      .roll = RollFingers,
                      .rollStretches = EvenFastStretches},
            PlayStyle{.name = "롤링2", .roll = RollHands, .rollStretches = FastStretches},
            PlayStyle{.name = "분업롤링2", .handsByColour = true, .roll = RollHands, .rollStretches = FastStretches},
            PlayStyle{.name = "kkdd2",
                      .handsByColour = true,
                      .fingersByColour = false,
                      .roll = RollFingers,
                      .rollStretches = FastStretches},
            PlayStyle{.name = "한손혹사1", .turns = EvenFastStretches},
            PlayStyle{.name = "분업혹사1", .handsByColour = true, .turns = EvenFastStretches},
            PlayStyle{.name = "이복역단혹사1", .turns = EvenFastStretches, .turnsStartOffHand = true},
            PlayStyle{.name = "한손혹사2", .turns = FastStretches},
            PlayStyle{.name = "분업혹사2", .handsByColour = true, .turns = FastStretches},
            PlayStyle{.name = "이복역단혹사2", .turns = FastStretches, .turnsStartOffHand = true},
            PlayStyle{.name = "부분양타", .turns = BeatStretches},
            PlayStyle{.name = "분업부분양타", .handsByColour = true, .turns = BeatStretches},
            PlayStyle{.name = "이복역단부분양타", .turns = BeatStretches, .turnsStartOffHand = true},
            PlayStyle{.name = "완전양타", .turns = WholeChart, .evenHands = true},
            PlayStyle{.name = "롤처리", .turns = StrokeBeatStretches, .doubleStrokes = true},
            PlayStyle{.name = "마이바찌한손혹사1", .turns = EvenFastStretches, .sticks = true},
            PlayStyle{.name = "마이바찌분업혹사1", .handsByColour = true, .turns = EvenFastStretches, .sticks = true},
            PlayStyle{.name = "마이바찌이복역단혹사1",
                      .turns = EvenFastStretches,
                      .turnsStartOffHand = true,
                      .sticks = true},
            PlayStyle{.name = "마이바찌부분양타", .turns = BeatStretches, .sticks = true},
            PlayStyle{.name = "마이바찌분업부분양타", .handsByColour = true, .turns = BeatStretches, .sticks = true},
            PlayStyle{.name = "마이바찌이복역단부분양타",
                      .turns = BeatStretches,
                      .turnsStartOffHand = true,
                      .sticks = true},
            PlayStyle{.name = "마이바찌롤처리", .turns = StrokeBeatStretches, .sticks = true, .doubleStrokes = true},
        };

        // The names of the rules a way of playing can be made of.
        template <typename Rule> struct NamedRule
        {
            Rule rule;
            StyleChoice choice;
        };
        constexpr StyleChoice NoChoice{"none", "없음"};
        constexpr StyleChoice MainHandTakesBoth{"main", "주손이 두 색"}, HandPerColour{"by_colour", "색마다 한 손"};
        constexpr StyleChoice KeyPerColour{"by_colour", "색마다 한 키"}, OneKeyPerHand{"one", "손마다 한 키"};
        constexpr StyleChoice StartsOwnHand{"own", "원래 손"}, StartsOffHand{"off", "반대손"};
        constexpr StyleChoice PlaysKeys{"keys", "키보드"}, PlaysSticks{"sticks", "마이바찌"};
        constexpr StyleChoice OneHitStrokes{"single", "1타"}, DoubleStrokes{"double", "롤처리"};
        constexpr StyleChoice OffHandSlower{"slower", "느림"}, OffHandEven{"even", "같음"};
        constexpr std::array StretchNames{
            NamedRule<Stretches>{EvenFastStretches, {"even_fast", "간격이 고른 연타"}},
            NamedRule<Stretches>{FastStretches, {"fast", "연타"}},
            NamedRule<Stretches>{BeatStretches, {"beat", "단타 간격까지"}},
            NamedRule<Stretches>{StrokeBeatStretches, {"stroke_beat", "롤처리의 단타 간격까지"}},
            NamedRule<Stretches>{WholeChart, {"whole", "전체"}},
        };
        constexpr std::array RollNames{
            NamedRule<RollRule>{RollHands, {"hands", "두 손"}},
            NamedRule<RollRule>{RollFingers, {"fingers", "두 손가락"}},
        };

        // NoChoice when none of `names` is the rule (a null rule: the way of playing does not use one).
        template <typename Rule, std::size_t Count>
        StyleChoice ChoiceOf(const std::array<NamedRule<Rule>, Count> &names, Rule rule)
        {
            for (const auto &named : names)
            {
                if (named.rule == rule)
                    return named.choice;
            }
            return NoChoice;
        }

        // Every hit with the hand and finger it has when nothing is rolled or played in turn.
        HandPlan PlainPlan(const std::vector<OneHandNote> &hits, const PlayStyle &style)
        {
            HandPlan plan;
            for (const auto &hit : hits)
            {
                const bool isKat = hit.finger == MiddleFinger;
                const int hand = style.handsByColour && isKat ? OffHand : MainHand;
                plan.hands.push_back(hand);
                plan.startHands.push_back(hand);
                plan.fingers.push_back(style.fingersByColour ? hit.finger : IndexFinger);
            }
            return plan;
        }

        // Rolls every run of one colour inside `stretch`.
        void RollRuns(HandPlan &plan, const std::vector<OneHandNote> &hits, const HitRange &stretch, RollRule roll)
        {
            const std::size_t end = stretch.first + stretch.count;
            for (std::size_t first = stretch.first; first < end;)
            {
                std::size_t last = first;
                while (last + 1 < end && hits[last + 1].finger == hits[first].finger)
                    ++last;
                roll(plan, {.first = first, .count = last - first + 1});
                first = last + 1;
            }
        }

        // Gives the hits of `stretch` to the two hands in turn.
        void TakeTurns(HandPlan &plan, const HitRange &stretch, bool startsOffHand)
        {
            const int first = startsOffHand ? OffHand : plan.startHands[stretch.first];
            for (std::size_t index = stretch.first; index < stretch.first + stretch.count; ++index)
            {
                plan.hands[index] = OtherHandAfter(first, index - stretch.first);
                if (startsOffHand)
                    plan.startHands[index] = OffHand;
            }
        }
    } // namespace

    bool AreUsable(const TempoParameters &parameters)
    {
        const bool times = parameters.beatTimes > 0.0 && parameters.windowMs >= 0.0;
        const bool beats = parameters.slowestBeatBpm > 0.0 && parameters.strokeBeatTimes > 0.0;
        return times && parameters.commonShare >= 0.0 && beats;
    }

    Tempo ReadTempo(const std::vector<OneHandNote> &hits, const TempoParameters &parameters, double sameGapRatio)
    {
        Tempo tempo{.sameGapRatio = sameGapRatio};
        std::vector<double> timesMs(hits.size());
        tempo.gapsMs.resize(hits.size());
        for (std::size_t index = 0; index < hits.size(); ++index)
        {
            timesMs[index] = Milliseconds(hits[index].time);
            if (index > 0)
                tempo.gapsMs[index] = timesMs[index] - timesMs[index - 1];
        }
        tempo.beatGapsMs = BeatGapsMs(timesMs, tempo.gapsMs, parameters, sameGapRatio);
        const auto limits = LimitsOf(tempo.beatGapsMs, sameGapRatio, parameters.strokeBeatTimes);
        tempo.fastRuns = RunsWithin(tempo.gapsMs, limits.fastMs, AtLimit::Ends);
        tempo.beatRuns = RunsWithin(tempo.gapsMs, limits.beatMs, AtLimit::GoesOn);
        tempo.strokeBeatRuns = RunsWithin(tempo.gapsMs, limits.strokeBeatMs, AtLimit::GoesOn);
        return tempo;
    }

    std::span<const PlayStyle> PlayStyles()
    {
        return Styles;
    }

    StyleTraits TraitsOf(const PlayStyle &style)
    {
        const bool takesTurns = style.turns != nullptr;
        return {.hands = style.handsByColour ? HandPerColour : MainHandTakesBoth,
                .fingers = style.fingersByColour ? KeyPerColour : OneKeyPerHand,
                .roll = ChoiceOf(RollNames, style.roll),
                .rollRange = ChoiceOf(StretchNames, style.rollStretches),
                .turns = ChoiceOf(StretchNames, style.turns),
                .turnStart = !takesTurns ? NoChoice : (style.turnsStartOffHand ? StartsOffHand : StartsOwnHand),
                .tool = style.sticks ? PlaysSticks : PlaysKeys,
                .strokes = style.doubleStrokes ? DoubleStrokes : OneHitStrokes,
                .offHand = style.evenHands ? OffHandEven : OffHandSlower};
    }

    bool Holds(const Assumption &assumption, const PlayStyle &style)
    {
        if (style.sticks != assumption.sticks)
            return false;
        return assumption.doubleStrokes || !style.doubleStrokes;
    }

    const PlayStyle *FindPlayStyle(std::string_view name)
    {
        const auto found = std::find_if(Styles.begin(), Styles.end(),
                                        [name](const PlayStyle &style) { return style.name == name; });
        return found == Styles.end() ? nullptr : &*found;
    }

    HandPlan AssignHands(const std::vector<OneHandNote> &hits, const Tempo &tempo, const PlayStyle &style)
    {
        auto plan = PlainPlan(hits, style);
        if (style.roll)
        {
            for (const auto &stretch : style.rollStretches(tempo))
                RollRuns(plan, hits, stretch, style.roll);
        }
        if (style.turns)
        {
            for (const auto &stretch : style.turns(tempo))
                TakeTurns(plan, stretch, style.turnsStartOffHand);
        }
        return plan;
    }
} // namespace rhythm_difficulty
