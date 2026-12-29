#include "StyleDifficulty.h"
#include "NoteTiming.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace rhythm_difficulty
{
    namespace
    {
        // The hits a way of playing is measured on, with the numbers to measure them with.
        struct Played
        {
            const std::vector<OneHandNote> &hits;
            const Tempo &tempo;
            const StyleInput &input;
            HandLevels &hands;
        };

        // Fills the level of every hit of `hand`: the hand's hits measured as one hand playing only them.
        void FillHandLevels(std::vector<StyleNote> &notes, const Played &played, const OneHandParameters &oneHand,
                            int hand)
        {
            const auto &hits = played.hits;
            std::vector<HandMotion> motions;
            std::vector<std::size_t> hitIndices;
            for (std::size_t index = 0; index < hits.size(); ++index)
            {
                if (notes[index].hand != hand)
                    continue;
                motions.push_back({.time = hits[index].time, .finger = notes[index].finger});
                hitIndices.push_back(index);
            }
            const auto &levels = played.hands.Of(std::move(motions), oneHand, played.input.stop);
            const double slower = hand == OffHand ? oneHand.offHandFactor : 1.0;
            for (std::size_t index = 0; index < hitIndices.size(); ++index)
                notes[hitIndices[index]].handLevel = levels[index] / slower;
        }

        // For every hit the fast notes of `tempo` it lies in, counted from 1; 0 outside fast notes.
        std::vector<std::size_t> FastRunOfHits(std::size_t count, const Tempo &tempo)
        {
            std::vector<std::size_t> runOf(count, 0);
            for (std::size_t run = 0; run < tempo.fastRuns.size(); ++run)
            {
                const auto &range = tempo.fastRuns[run];
                for (std::size_t index = range.first; index < range.first + range.count; ++index)
                    runOf[index] = run + 1;
            }
            return runOf;
        }

        // Marks the hits of every stroke that has another size than the stroke before it in the same fast notes.
        void MarkUnevenStrokes(std::vector<StyleNote> &notes, const std::vector<Stroke> &strokes, const Tempo &tempo)
        {
            const auto runOf = FastRunOfHits(notes.size(), tempo);
            for (std::size_t stroke = 1; stroke < strokes.size(); ++stroke)
            {
                const auto &before = strokes[stroke - 1].hits, &own = strokes[stroke].hits;
                const bool together = runOf[own.first] != 0 && runOf[own.first] == runOf[before.first];
                if (!together || own.count == before.count)
                    continue;
                for (std::size_t index = own.first; index < own.first + own.count; ++index)
                    notes[index].isUnevenStroke = true;
            }
        }

        // Fills the level of every hit of `hand` from the hand's strokes, measured as one hand playing only them.
        void FillStrokeLevels(std::vector<StyleNote> &notes, const Played &played, const std::vector<Stroke> &strokes,
                              const StrokeRules &rules, int hand)
        {
            const auto &hits = played.hits;
            std::vector<HandMotion> motions;
            std::vector<HitRange> ranges;
            for (const auto &stroke : strokes)
            {
                if (stroke.hand != hand)
                    continue;
                motions.push_back(MotionOf(hits, stroke.hits, rules));
                ranges.push_back(stroke.hits);
            }
            const auto &levels = played.hands.Of(std::move(motions), rules.oneHand, played.input.stop);
            const double slower = hand == OffHand ? rules.oneHand.offHandFactor : 1.0;
            for (std::size_t motion = 0; motion < ranges.size(); ++motion)
            {
                for (std::size_t index = ranges[motion].first; index < ranges[motion].first + ranges[motion].count; ++index)
                    notes[index].handLevel = levels[motion] / slower;
            }
        }

        // `hits` played with double strokes: cut into strokes that the hands take in turn where the way of playing
        // takes turns, from the main hand on, with the level of each hand's strokes at their hits.
        std::vector<StyleNote> StrokedNotes(const Played &played, const PlayStyle &style, const StrokeRules &rules)
        {
            const auto &hits = played.hits;
            const auto strokes = CutStrokes(hits, played.tempo, style.turns(played.tempo), rules);
            std::vector<StyleNote> notes(hits.size());
            for (const auto &stroke : strokes)
            {
                for (std::size_t index = stroke.hits.first; index < stroke.hits.first + stroke.hits.count; ++index)
                {
                    notes[index].hand = stroke.hand;
                    notes[index].finger = hits[index].finger;
                    notes[index].startHand = MainHand;
                    notes[index].isStrokeSecond = index > stroke.hits.first;
                }
            }
            MarkUnevenStrokes(notes, strokes, played.tempo);
            for (int hand = 0; hand < HandCount; ++hand)
                FillStrokeLevels(notes, played, strokes, rules, hand);
            return notes;
        }

        // The off-hand factor of a way of playing whose two hands are as fast as each other.
        constexpr double EvenHandFactor = 1.0;

        // `played.hits` played the way of `style`: the hand, the finger and the hand's level of every hit. A hand
        // with a stick cannot slide or trill, so its notes of another colour take the stick's change factor.
        std::vector<StyleNote> PlayedNotes(const Played &played, const PlayStyle &style)
        {
            const auto &numbers = played.input.parameters;
            auto oneHand = played.input.oneHand;
            if (style.sticks)
                oneHand.changeFactor = numbers.stickChangeFactor;
            if (style.evenHands)
                oneHand.offHandFactor = EvenHandFactor;
            if (style.doubleStrokes)
                return StrokedNotes(played, style,
                                    {oneHand, style.sticks ? numbers.stickDoubleStrokes : numbers.doubleStrokes});
            const auto plan = AssignHands(played.hits, played.tempo, style);
            std::vector<StyleNote> notes(played.hits.size());
            for (std::size_t index = 0; index < notes.size(); ++index)
            {
                notes[index].hand = plan.hands[index];
                notes[index].finger = plan.fingers[index];
                notes[index].startHand = plan.startHands[index];
            }
            for (int hand = 0; hand < HandCount; ++hand)
                FillHandLevels(notes, played, oneHand, hand);
            return notes;
        }

        // Fills `hand`'s line at the hits between two of its hits, `earlier` and `later`, when the hand does not
        // rest between them.
        void FillBetween(std::vector<StyleNote> &notes, const StyleInput &input, int hand, std::size_t earlier,
                         std::size_t later)
        {
            const double earlierMs = Milliseconds(input.hits[earlier].time);
            const double spanMs = Milliseconds(input.hits[later].time) - earlierMs;
            if (spanMs > input.parameters.handRestMs)
                return;
            const double from = notes[earlier].handLevel, change = notes[later].handLevel - from;
            for (std::size_t index = earlier + 1; index < later; ++index)
            {
                const double sinceMs = Milliseconds(input.hits[index].time) - earlierMs;
                notes[index].handLevels[static_cast<std::size_t>(hand)] =
                    from + change * sinceMs / std::max(spanMs, ShortestGapMs);
            }
        }

        // Fills `hand`'s physical line: its own level at its hits, and between them the value read off the line.
        void FillHandLine(std::vector<StyleNote> &notes, const StyleInput &input, int hand)
        {
            std::optional<std::size_t> earlier;
            for (std::size_t index = 0; index < notes.size(); ++index)
            {
                if (notes[index].hand != hand)
                    continue;
                notes[index].handLevels[static_cast<std::size_t>(hand)] = notes[index].handLevel;
                if (earlier)
                    FillBetween(notes, input, hand, *earlier, index);
                earlier = index;
            }
        }

        // Fills the reading speed of every hit: that of the reading, times the off-hand weight when the reading
        // point the hit is read with was hit with the other hand than the start hand, and times the uneven-stroke
        // weight at a stroke of another size than the one before it.
        void FillReadingSpeeds(std::vector<StyleNote> &notes, const StyleInput &input)
        {
            bool isOffHandRead = false;
            for (std::size_t index = 0; index < notes.size(); ++index)
            {
                auto &note = notes[index];
                if (input.reading.notes[index].isReadingPoint)
                    isOffHandRead = note.hand != note.startHand;
                note.isOffHandRead = isOffHandRead;
                const double weight = isOffHandRead ? input.parameters.offHandReadingWeight : 1.0;
                const double uneven = note.isUnevenStroke ? input.parameters.unevenStrokeReadingWeight : 1.0;
                note.readingSpeed = input.reading.notes[index].speed * weight * uneven;
            }
        }

        // The reading speed as a line over time: the speed of a hit holds from that hit to the next one.
        class SpeedLine
        {
          public:
            SpeedLine(const std::vector<OneHandNote> &hits, const std::vector<StyleNote> &notes)
                : timesMs_(hits.size()), speeds_(hits.size()), areas_(hits.size())
            {
                for (std::size_t index = 0; index < hits.size(); ++index)
                {
                    timesMs_[index] = Milliseconds(hits[index].time);
                    speeds_[index] = notes[index].readingSpeed;
                }
                for (std::size_t index = 0; index + 1 < hits.size(); ++index)
                    areas_[index + 1] = areas_[index] + speeds_[index] * (timesMs_[index + 1] - timesMs_[index]);
            }

            // The speed averaged over `windowMs` before and after hit `index`, cut at the first and the last hit.
            [[nodiscard]] double AverageAround(std::size_t index, double windowMs) const
            {
                const double fromMs = std::max(timesMs_[index] - windowMs, timesMs_.front());
                const double toMs = std::min(timesMs_[index] + windowMs, timesMs_.back());
                if (toMs <= fromMs)
                    return speeds_[index];
                return (AreaUpTo(toMs) - AreaUpTo(fromMs)) / (toMs - fromMs);
            }

          private:
            // The area under the line from the first hit to `timeMs`.
            [[nodiscard]] double AreaUpTo(double timeMs) const
            {
                constexpr std::size_t LeastHits = 2;
                if (timesMs_.size() < LeastHits)
                    return 0.0;
                const auto after = std::upper_bound(timesMs_.begin(), timesMs_.end(), timeMs);
                if (after == timesMs_.begin())
                    return 0.0;
                const auto hit = static_cast<std::size_t>(after - timesMs_.begin()) - 1;
                const std::size_t piece = std::min(hit, timesMs_.size() - LeastHits);
                return areas_[piece] + speeds_[piece] * (timeMs - timesMs_[piece]);
            }

            std::vector<double> timesMs_;
            std::vector<double> speeds_;
            // The area under the line from the first hit to every hit.
            std::vector<double> areas_;
        };

        // Fills the reading value and the difficulty of every hit, and the summary of `result`.
        void FillDifficulties(StyleResult &result, const StyleInput &input)
        {
            const SpeedLine line(input.hits, result.notes);
            const double windowMs = input.parameters.readingWindowMs;
            double sum = 0.0;
            for (std::size_t index = 0; index < result.notes.size(); ++index)
            {
                auto &note = result.notes[index];
                note.physical = std::max(note.handLevels[MainHand], note.handLevels[OffHand]);
                note.reading = windowMs > 0.0 ? line.AverageAround(index, windowMs) : note.readingSpeed;
                note.difficulty = JoinedDifficulty(note.physical, note.reading, input.parameters);
                result.peakPhysical = std::max(result.peakPhysical, note.physical);
                result.peakReading = std::max(result.peakReading, note.reading);
                result.peakDifficulty = std::max(result.peakDifficulty, note.difficulty);
                sum += note.difficulty;
            }
            if (!result.notes.empty())
                result.meanDifficulty = sum / static_cast<double>(result.notes.size());
        }
    } // namespace

    bool AreUsable(const StyleParameters &parameters)
    {
        if (!AreUsable(parameters.tempo))
            return false;
        const bool reading = parameters.offHandReadingWeight >= 0.0 && parameters.readingWindowMs >= 0.0;
        const bool physical = parameters.handRestMs >= 0.0 && parameters.physicalBase > 0.0;
        const bool powers = parameters.physicalPower > 0.0 && parameters.joinPower > 0.0;
        const bool strokes = AreUsable(parameters.doubleStrokes) && AreUsable(parameters.stickDoubleStrokes);
        const bool sticks = parameters.stickChangeFactor > 0.0 && parameters.unevenStrokeReadingWeight >= 0.0;
        const bool plain = reading && physical && powers;
        return plain && strokes && sticks;
    }

    double JoinedDifficulty(double physical, double reading, const StyleParameters &parameters)
    {
        const double base = parameters.physicalBase;
        const double scaled = base * std::pow(physical / base, parameters.physicalPower);
        const double joined = std::pow(scaled, parameters.joinPower) + std::pow(reading, parameters.joinPower);
        return std::pow(joined, 1.0 / parameters.joinPower);
    }

    namespace
    {
        // Fills both hands' physical lines.
        void FillHandLines(std::vector<StyleNote> &notes, const StyleInput &input)
        {
            for (int hand = 0; hand < HandCount; ++hand)
                FillHandLine(notes, input, hand);
        }

        // The chart played without buzzing, with both hands' physical lines.
        std::vector<StyleNote> PlainNotes(const StyleInput &input, const PlayStyle &style, HandLevels &hands)
        {
            auto notes = PlayedNotes({input.hits, input.tempo, input, hands}, style);
            FillHandLines(notes, input);
            return notes;
        }

        // The chart played with the motions of `play`, with both hands' physical lines: the hands are settled and
        // measured on the first hits of the motions alone, and the other hits of a motion go with their first.
        std::vector<StyleNote> AllBuzzedNotes(const StyleInput &input, const PlayStyle &style, const BuzzedPlay &play,
                                              HandLevels &hands)
        {
            const auto played = PlayedNotes({play.leaders, play.tempo, input, hands}, style);
            std::vector<StyleNote> notes(input.hits.size());
            for (std::size_t index = 0; index < notes.size(); ++index)
                notes[index] = played[play.places[index]];
            FillHandLines(notes, input);
            return notes;
        }

        // For every hit how much of the buzz counts there: inside a buzzed run that of the run, after it that of
        // the last buzzed run (what it left in the hands), and nothing at a hit that comes too soon after a run.
        std::vector<double> SharesOf(const BuzzPlan &buzzes)
        {
            std::vector<double> shares(buzzes.strengths.size());
            double last = 0.0;
            for (std::size_t index = 0; index < shares.size(); ++index)
            {
                if (buzzes.strengths[index] > 0.0)
                    last = buzzes.strengths[index];
                shares[index] = last;
            }
            for (const std::size_t index : buzzes.unrested)
                shares[index] = 0.0;
            return shares;
        }

        // The chart played with the motions of `play` as far as the buzz counts at every hit: the physical values
        // lie that share of the way from `notes`, the chart played without buzzing, to the chart played all buzzed. A
        // hit where none of it counts is the hit played without buzzing.
        std::vector<StyleNote> BuzzedNotes(std::vector<StyleNote> notes, const StyleInput &input, const PlayStyle &style,
                                           const BuzzedPlay &play, HandLevels &hands)
        {
            const auto buzzed = AllBuzzedNotes(input, style, play, hands);
            for (std::size_t index = 0; index < notes.size(); ++index)
            {
                const double share = play.shares[index];
                if (share <= 0.0)
                    continue;
                const auto plain = notes[index];
                notes[index] = buzzed[index];
                notes[index].handLevel = std::lerp(plain.handLevel, buzzed[index].handLevel, share);
                for (std::size_t hand = 0; hand < plain.handLevels.size(); ++hand)
                    notes[index].handLevels[hand] =
                        std::lerp(plain.handLevels[hand], buzzed[index].handLevels[hand], share);
            }
            return notes;
        }

        // Double strokes take the fast notes two at a time; they are not buzzed on top of that.
        bool IsBuzzed(const PlayStyle &style, const BuzzedPlay &play)
        {
            return play.buzzes && !style.doubleStrokes;
        }

        // The result of `style` from its notes, whose hands and physical lines must be there.
        StyleResult ResultOf(std::vector<StyleNote> notes, const StyleInput &input, const PlayStyle &style)
        {
            StyleResult result{.name = style.name, .notes = std::move(notes)};
            FillReadingSpeeds(result.notes, input);
            FillDifficulties(result, input);
            return result;
        }

        StyleResult MeasureWith(const StyleInput &input, const PlayStyle &style, const BuzzedPlay &play,
                                HandLevels &hands)
        {
            auto notes = PlainNotes(input, style, hands);
            if (IsBuzzed(style, play))
                notes = BuzzedNotes(std::move(notes), input, style, play, hands);
            return ResultOf(std::move(notes), input, style);
        }
    } // namespace

    BuzzedPlay PlanBuzzedPlay(const StyleInput &input)
    {
        const auto plan = PlanBuzzes(input.hits, input.tempo, input.buzz);
        BuzzedPlay play{.buzzes = plan.buzzes};
        if (!play.buzzes)
            return play;
        play.places.resize(input.hits.size());
        for (std::size_t index = 0; index < input.hits.size(); ++index)
        {
            if (plan.leaders[index] != index)
            {
                play.places[index] = play.places[plan.leaders[index]];
                continue;
            }
            play.places[index] = play.leaders.size();
            play.leaders.push_back(input.hits[index]);
        }
        play.tempo = ReadTempo(play.leaders, input.parameters.tempo, input.tempo.sameGapRatio);
        play.shares = SharesOf(plan);
        return play;
    }

    LooseStyle MeasureLoosely(const StyleInput &input, const PlayStyle &style, const BuzzedPlay &play, HandLevels &hands)
    {
        auto notes = PlainNotes(input, style, hands);
        LooseStyle loose;
        if (IsBuzzed(style, play))
            loose.buzzed = ResultOf(BuzzedNotes(notes, input, style, play, hands), input, style);
        loose.plain = ResultOf(std::move(notes), input, style);
        return loose;
    }

    StyleResult MeasureStyle(const StyleInput &input, const PlayStyle &style)
    {
        const HandCurves curves(input.oneHand);
        HandLevels hands(curves);
        return MeasureWith(input, style, PlanBuzzedPlay(input), hands);
    }

    double ValueExceededBy(const StyleResult &result, double StyleNote::*value, double share)
    {
        if (result.notes.empty())
            return 0.0;
        std::vector<double> values;
        values.reserve(result.notes.size());
        for (const auto &note : result.notes)
            values.push_back(note.*value);
        const double below = (1.0 - std::clamp(share, 0.0, 1.0)) * static_cast<double>(values.size());
        const auto rank = std::min(static_cast<std::size_t>(below), values.size() - 1);
        const auto ranked = values.begin() + static_cast<std::ptrdiff_t>(rank);
        std::ranges::nth_element(values, ranked);
        return *ranked;
    }

    std::vector<StyleResult> MeasureStyles(const StyleInput &input)
    {
        const auto play = PlanBuzzedPlay(input);
        const HandCurves curves(input.oneHand);
        HandLevels hands(curves);
        std::vector<StyleResult> results;
        for (const auto &style : PlayStyles())
        {
            if (input.stop.stop_requested())
                break;
            results.push_back(MeasureWith(input, style, play, hands));
        }
        return results;
    }
} // namespace rhythm_difficulty
