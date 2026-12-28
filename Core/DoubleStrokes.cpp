#include "DoubleStrokes.h"
#include "NoteTiming.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace rhythm_difficulty
{
    namespace
    {
        // A hand that takes every second double stroke moves once in four hits: as often as a jack at half the
        // stream's 16th-note BPM.
        constexpr double StreamBpmPerHandBpm = 2.0;
        // A stroke is one hit or two; 0 stands for "no stroke yet" at the start of the chart.
        constexpr std::size_t LargestStroke = 2;
        constexpr std::size_t StrokeSizes = LargestStroke + 1;

        // The 16th-note BPM the player of level LevelBpm reaches with double strokes like the one over `first`
        // and the hit after it.
        double ReachedBpm(const std::vector<OneHandNote> &hits, std::size_t first, const StrokeRules &rules)
        {
            const auto &numbers = rules.doubleStrokes;
            if (hits[first].finger != hits[first + 1].finger)
                return hits[first].finger == MiddleFinger ? numbers.katDonBpm : numbers.donKatBpm;
            const double gapMs = Milliseconds(hits[first + 1].time) - Milliseconds(hits[first].time);
            return std::lerp(numbers.sameExactBpm, numbers.sameMashedBpm, MashedShare(gapMs, rules.oneHand));
        }

        // What is known of the strokes so far when cutting: the sizes of the last strokes, the latest first (0: no
        // such stroke yet), and the hand that takes the next one. The hands take the strokes in turn, so the next
        // stroke's own hand played the second of them and the fourth: enough to tell a finger's return.
        constexpr std::size_t RememberedStrokes = 4;
        constexpr std::size_t OwnPrevious = 1, OwnEarlier = 3;
        // A stroke repeats when it holds the same notes as one of this many strokes before it: the stroke before
        // it or the one before that, as a group does when a passage is cut for reading.
        constexpr std::size_t RepeatedStrokes = 2;
        // `startTaken` is one of two.
        constexpr std::size_t TakenStates = 2;
        struct CutState
        {
            std::array<std::size_t, RememberedStrokes> sizes{};
            int nextHand{MainHand};
            // True when the next hit goes on with a run (hits of one colour that follow each other in the same
            // fast notes) whose first hit a stroke over both colours took.
            bool startTaken{};

            [[nodiscard]] std::size_t Index() const
            {
                std::size_t index = 0;
                for (std::size_t back = RememberedStrokes; back > 0; --back)
                    index = index * StrokeSizes + sizes[back - 1];
                index = index * HandCount + static_cast<std::size_t>(nextHand);
                return index * TakenStates + (startTaken ? 1 : 0);
            }

            // The state after one more stroke of `size` hits, with the `startTaken` that follows it.
            [[nodiscard]] CutState After(std::size_t size, bool taken) const
            {
                CutState next{.nextHand = HandCount - 1 - nextHand, .startTaken = taken};
                next.sizes.front() = size;
                for (std::size_t back = 1; back < RememberedStrokes; ++back)
                    next.sizes[back] = sizes[back - 1];
                return next;
            }

            // The state before the last stroke, when the stroke before all those remembered then had `earliest` hits
            // and `startTaken` was `taken`.
            [[nodiscard]] CutState Before(std::size_t earliest, bool taken) const
            {
                CutState previous{.nextHand = HandCount - 1 - nextHand, .startTaken = taken};
                for (std::size_t back = 1; back < RememberedStrokes; ++back)
                    previous.sizes[back - 1] = sizes[back];
                previous.sizes.back() = earliest;
                return previous;
            }

            // How many hits before the next stroke the remembered stroke `back` starts.
            [[nodiscard]] std::size_t HitsBackTo(std::size_t back) const
            {
                std::size_t hits = 0;
                for (std::size_t stroke = 0; stroke <= back; ++stroke)
                    hits += sizes[stroke];
                return hits;
            }
        };

        constexpr std::size_t CountStates()
        {
            std::size_t count = HandCount * TakenStates;
            for (std::size_t stroke = 0; stroke < RememberedStrokes; ++stroke)
                count *= StrokeSizes;
            return count;
        }
        constexpr std::size_t CutStates = CountStates();

        CutState StateOf(std::size_t index)
        {
            const std::size_t untaken = index / TakenStates;
            CutState state{.nextHand = static_cast<int>(untaken % HandCount), .startTaken = index % TakenStates == 1};
            std::size_t sizes = untaken / HandCount;
            for (auto &size : state.sizes)
            {
                size = sizes % StrokeSizes;
                sizes /= StrokeSizes;
            }
            return state;
        }

        // How good a way to reach a state is: how many double strokes of one colour it has, counting those a
        // repeating stroke took the place of, and how much it loads the hands.
        struct Reached
        {
            double load{std::numeric_limits<double>::infinity()};
            std::size_t sameColourStrokes{};

            // True when this way is better than `other`: any way is better than none, then the one with more
            // strokes of one colour, then the lighter one.
            [[nodiscard]] bool Beats(const Reached &other) const
            {
                if (!std::isfinite(other.load))
                    return std::isfinite(load);
                if (sameColourStrokes != other.sameColourStrokes)
                    return sameColourStrokes > other.sameColourStrokes;
                return load < other.load;
            }
        };
        using ReachedAt = std::array<Reached, CutStates>;

        // What the state before the last stroke of the best way to a state held that the state does not tell: the
        // size of the stroke before all those it remembers, and its `startTaken`. To walk back by.
        struct CameFrom
        {
            std::uint8_t earliest{};
            bool startTaken{};
        };
        using CameFromAt = std::array<CameFrom, CutStates>;

        // For every hit whether it and the next hit lie in the same fast notes: the two may be one stroke.
        std::vector<bool> Pairable(std::size_t count, const Tempo &tempo)
        {
            std::vector<bool> pairable(count, false);
            for (const auto &run : tempo.fastRuns)
            {
                for (std::size_t index = run.first; index + 1 < run.first + run.count; ++index)
                    pairable[index] = true;
            }
            return pairable;
        }

        // For every hit its run: the hits of its colour that follow each other with it inside the same fast notes.
        std::vector<HitRange> ColourRuns(const std::vector<OneHandNote> &hits, const std::vector<bool> &pairable)
        {
            std::vector<HitRange> runs(hits.size());
            for (std::size_t first = 0; first < hits.size();)
            {
                std::size_t end = first + 1;
                while (end < hits.size() && pairable[end - 1] && hits[end].finger == hits[first].finger)
                    ++end;
                for (std::size_t index = first; index < end; ++index)
                    runs[index] = {.first = first, .count = end - first};
                first = end;
            }
            return runs;
        }

        // What every stretch of a chart is cut with.
        struct CutInput
        {
            const std::vector<OneHandNote> &hits;
            const StrokeRules &rules;
            const std::vector<bool> &pairable;
            const std::vector<HitRange> &runs;
        };

        // Cuts the hits of one stretch one stroke at a time, keeping the best way to each state. Only the ways to
        // the hits a stroke from the current hit can end at are kept, and for every hit what to walk back by.
        class Cutter
        {
          public:
            Cutter(const CutInput &input, const HitRange &stretch)
                : hits_(input.hits), rules_(input.rules), pairable_(input.pairable), runs_(input.runs),
                  first_(stretch.first), end_(stretch.first + stretch.count), cameFrom_(stretch.count + 1)
            {
                ahead_.front()[CutState{}.Index()].load = 0.0;
                for (std::size_t at = first_; at < end_; ++at)
                {
                    for (std::size_t index = 0; index < CutStates; ++index)
                        Extend(at, StateOf(index));
                    std::rotate(ahead_.begin(), ahead_.begin() + 1, ahead_.end());
                    ahead_.back().fill(Reached{});
                }
            }

            // Adds the strokes of the best cut to `strokes`, in order. The hand of a stroke is the one that does not
            // take the stroke after it.
            void AppendStrokes(std::vector<Stroke> &strokes) const
            {
                const auto before = static_cast<std::ptrdiff_t>(strokes.size());
                auto state = Best();
                for (std::size_t end = end_; end > first_;)
                {
                    const std::size_t size = state.sizes.front();
                    strokes.push_back({.hits = {.first = end - size, .count = size}, .hand = HandCount - 1 - state.nextHand});
                    const auto &from = cameFrom_[end - first_][state.Index()];
                    state = state.Before(from.earliest, from.startTaken);
                    end -= size;
                }
                std::reverse(strokes.begin() + before, strokes.end());
            }

          private:
            void Extend(std::size_t at, const CutState &from)
            {
                const Reached start = ahead_.front()[from.Index()];
                if (!std::isfinite(start.load))
                    return;
                const std::size_t largest = at + 1 < end_ && pairable_[at] ? LargestStroke : 1;
                for (std::size_t size = 1; size <= largest; ++size)
                {
                    const Reached way{.load = start.load + LoadOf(at, size, from),
                                      .sameColourStrokes = start.sameColourStrokes + CountedFor(at, size, from)};
                    const std::size_t to = from.After(size, IsStartTakenAfter(at, size, from)).Index();
                    if (!way.Beats(ahead_[size][to]))
                        continue;
                    ahead_[size][to] = way;
                    cameFrom_[at + size - first_][to] = {.earliest = static_cast<std::uint8_t>(from.sizes.back()),
                                                .startTaken = from.startTaken};
                }
            }

            [[nodiscard]] bool IsMixed(std::size_t at, std::size_t size) const
            {
                return size == LargestStroke && hits_[at].finger != hits_[at + 1].finger;
            }

            // CutState::startTaken after the stroke of `size` hits from hit `at`.
            [[nodiscard]] bool IsStartTakenAfter(std::size_t at, std::size_t size, const CutState &from) const
            {
                const std::size_t next = at + size;
                if (next >= end_ || runs_[next].first == next)
                    return false;
                return IsMixed(at, size) || from.startTaken;
            }

            // What the stroke of `size` hits from hit `at` counts as: 1 for a double stroke of one colour, and for
            // a double stroke over both colours that repeats as many as it takes the place of.
            [[nodiscard]] std::size_t CountedFor(std::size_t at, std::size_t size, const CutState &from) const
            {
                if (size < LargestStroke)
                    return 0;
                if (!IsMixed(at, size))
                    return 1;
                return Repeats(at, from) ? Displaced(at, from) : 0;
            }

            // How many double strokes of one colour the stroke over both colours from hit `at` takes the place of.
            // Its first hit ends a run and its second starts one, and a run holds one such stroke for every two
            // hits: taking a hit off an even count of hits takes a stroke away.
            [[nodiscard]] std::size_t Displaced(std::size_t at, const CutState &from) const
            {
                const std::size_t ended = at + 1 - runs_[at].first - (from.startTaken ? 1 : 0);
                const std::size_t started = runs_[at + 1].count;
                return (ended % 2 == 0 ? 1 : 0) + (started % 2 == 0 ? 1 : 0);
            }

            // True when hits `at` and `at + 1` hold the same notes as the stroke before them or the one before
            // that, in the same fast notes.
            [[nodiscard]] bool Repeats(std::size_t at, const CutState &from) const
            {
                for (std::size_t back = 0; back < RepeatedStrokes; ++back)
                {
                    if (RepeatsStroke(at, from, back))
                        return true;
                }
                return false;
            }

            [[nodiscard]] bool RepeatsStroke(std::size_t at, const CutState &from, std::size_t back) const
            {
                if (from.sizes[back] != LargestStroke)
                    return false;
                const std::size_t earlier = at - from.HitsBackTo(back);
                const bool first = hits_[earlier].finger == hits_[at].finger;
                return first && hits_[earlier + 1].finger == hits_[at + 1].finger && IsLinked(earlier, at);
            }

            // True when the hits from `first` to `last` lie in the same fast notes.
            [[nodiscard]] bool IsLinked(std::size_t first, std::size_t last) const
            {
                for (std::size_t index = first; index < last; ++index)
                {
                    if (!pairable_[index])
                        return false;
                }
                return true;
            }

            // The motion of the remembered stroke `back` of `from`, the next stroke starting at hit `at`.
            [[nodiscard]] HandMotion Remembered(std::size_t at, const CutState &from, std::size_t back) const
            {
                return MotionOf(hits_, {.first = at - from.HitsBackTo(back), .count = from.sizes[back]}, rules_);
            }

            // What the stroke of `size` hits from hit `at` loads its hand with over the time since the same hand's
            // stroke before it: its speed there to the speed power, times that time. The speed is the larger of
            // MotionSpeed and the finger's return, the finger having last hit in the hand's stroke before that
            // one. Nothing for a hand's first stroke.
            [[nodiscard]] double LoadOf(std::size_t at, std::size_t size, const CutState &from) const
            {
                if (from.sizes[OwnPrevious] == 0)
                    return 0.0;
                const auto &numbers = rules_.oneHand;
                const auto previous = Remembered(at, from, OwnPrevious);
                const auto motion = MotionOf(hits_, {.first = at, .count = size}, rules_);
                const double gapMs = Milliseconds(motion.time) - Milliseconds(previous.time);
                double speed = MotionSpeed(previous, motion, gapMs, numbers);
                if (from.sizes[OwnEarlier] > 0)
                    speed = std::max(speed, ReturnAfter(Remembered(at, from, OwnEarlier), previous, motion));
                const double slower = from.nextHand == OffHand ? numbers.offHandFactor : 1.0;
                return std::pow(speed / slower, numbers.speedPower) * gapMs;
            }

            // The return of `motion`'s finger when it last hit in `earlier`, two of the hand's strokes before.
            [[nodiscard]] double ReturnAfter(const HandMotion &earlier, const HandMotion &previous,
                                             const HandMotion &motion) const
            {
                if (earlier.strokeWeight || earlier.finger != motion.finger)
                    return 0.0;
                const double sinceMs = Milliseconds(motion.time) - Milliseconds(earlier.time);
                return ReturnSpeed(previous, motion, sinceMs, rules_.oneHand);
            }

            [[nodiscard]] CutState Best() const
            {
                std::size_t best = 0;
                for (std::size_t index = 1; index < CutStates; ++index)
                {
                    if (ahead_.front()[index].Beats(ahead_.front()[best]))
                        best = index;
                }
                return StateOf(best);
            }

            const std::vector<OneHandNote> &hits_;
            StrokeRules rules_;
            const std::vector<bool> &pairable_;
            const std::vector<HitRange> &runs_;
            // The stretch: its first hit and the hit after its last.
            std::size_t first_;
            std::size_t end_;
            // The best way to every state at the current hit and at the hits a stroke from it can end at.
            std::array<ReachedAt, LargestStroke + 1> ahead_{};
            // For every count of the stretch's hits and every state there what the best way to it came from.
            std::vector<CameFromAt> cameFrom_;
        };

        // One stroke of the main hand for every hit from `first` up to `end`.
        void AppendSingles(std::vector<Stroke> &strokes, std::size_t first, std::size_t end)
        {
            for (std::size_t index = first; index < end; ++index)
                strokes.push_back({.hits = {.first = index, .count = 1}, .hand = MainHand});
        }
    } // namespace

    bool AreUsable(const DoubleStrokeParameters &parameters)
    {
        const bool same = parameters.sameExactBpm > 0.0 && parameters.sameMashedBpm > 0.0;
        return same && parameters.katDonBpm > 0.0 && parameters.donKatBpm > 0.0;
    }

    HandMotion MotionOf(const std::vector<OneHandNote> &hits, const HitRange &stroke, const StrokeRules &rules)
    {
        const auto &first = hits[stroke.first];
        if (stroke.count < LargestStroke)
            return {.time = first.time, .finger = first.finger};
        HandMotion motion{.time = first.time};
        if (first.finger == hits[stroke.first + 1].finger)
            motion.finger = first.finger;
        motion.strokeWeight = StreamBpmPerHandBpm * LevelBpm / ReachedBpm(hits, stroke.first, rules);
        return motion;
    }

    std::vector<Stroke> CutStrokes(const std::vector<OneHandNote> &hits, const Tempo &tempo,
                                   const std::vector<HitRange> &stretches, const StrokeRules &rules)
    {
        const auto pairable = Pairable(hits.size(), tempo);
        const auto runs = ColourRuns(hits, pairable);
        const CutInput input{.hits = hits, .rules = rules, .pairable = pairable, .runs = runs};
        std::vector<Stroke> strokes;
        std::size_t next = 0;
        for (const auto &stretch : stretches)
        {
            AppendSingles(strokes, next, stretch.first);
            Cutter(input, stretch).AppendStrokes(strokes);
            next = stretch.first + stretch.count;
        }
        AppendSingles(strokes, next, hits.size());
        return strokes;
    }
} // namespace rhythm_difficulty
