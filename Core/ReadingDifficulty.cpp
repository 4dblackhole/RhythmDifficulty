#include "ReadingDifficulty.h"
#include "NoteTiming.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace rhythm_difficulty
{
    namespace
    {
        struct Repeat
        {
            double share{1.0};
            std::size_t period{};
            std::size_t count{};
        };

        // For every unit length (first index) and group (second index), how many times in a row the unit of that
        // many groups that starts at the group has come again whole. 0 when it does not repeat the unit before it.
        // Filled in the order of the groups.
        using RepeatCounts = std::vector<std::vector<std::size_t>>;

        // What the repeat search looks at.
        struct Reading
        {
            const std::vector<OneHandNote> &hits;
            const ReadingParameters &parameters;
            // The gap before every hit. The first hit has none; its entry is not read.
            const std::vector<double> &gapsMs;
            const ReadingTree &tree;
        };

        bool IsSameGap(double first, double second, const ReadingParameters &parameters)
        {
            return std::max(first, second) <= std::min(first, second) * parameters.sameGapRatio;
        }

        // The gap before every hit. The first hit has none; its entry is not read.
        std::vector<double> GapsMs(const std::vector<OneHandNote> &hits)
        {
            std::vector<double> gapsMs(hits.size());
            for (std::size_t index = 1; index < hits.size(); ++index)
                gapsMs[index] =
                    std::max(Milliseconds(hits[index].time) - Milliseconds(hits[index - 1].time), ShortestGapMs);
            return gapsMs;
        }

        // The shorter of the gaps on either side of hit `index`: the gap of the passage the hit belongs to.
        double OwnGapMs(const std::vector<double> &gapsMs, std::size_t index)
        {
            double ownMs = std::numeric_limits<double>::infinity();
            if (index > 0)
                ownMs = gapsMs[index];
            if (index + 1 < gapsMs.size())
                ownMs = std::min(ownMs, gapsMs[index + 1]);
            return ownMs;
        }

        // True when hit `index` (not the first) follows the hit before it in one passage: the gap between them is
        // the gap of both.
        bool Follows(const std::vector<double> &gapsMs, std::size_t index, const ReadingParameters &parameters)
        {
            const double gapMs = gapsMs[index];
            return IsSameGap(gapMs, OwnGapMs(gapsMs, index - 1), parameters) &&
                   IsSameGap(gapMs, OwnGapMs(gapsMs, index), parameters);
        }

        // The passages: a hit that does not follow the hit before it starts one.
        std::vector<ReadingPassage> Passages(const std::vector<double> &gapsMs, const ReadingParameters &parameters)
        {
            std::vector<ReadingPassage> passages;
            for (std::size_t index = 0; index < gapsMs.size(); ++index)
            {
                if (index == 0 || !Follows(gapsMs, index, parameters))
                {
                    passages.push_back({.hits = {.first = index, .count = 1}});
                    continue;
                }
                ++passages.back().hits.count;
            }
            return passages;
        }

        // True when the passage after `passage` is read from the last hit of `passage` too: the colour changes at
        // that hit and the gap after it is the gap of the hit after it, so the rhythm changes there. d d d k . d . k
        // is d d d k and k d k, with the kat in both.
        bool IsSharedWithTheNext(const std::vector<OneHandNote> &hits, const std::vector<double> &gapsMs,
                                 const HitRange &passage, const ReadingParameters &parameters)
        {
            const std::size_t last = passage.first + passage.count - 1, next = last + 1;
            if (passage.count < 2 || next >= hits.size())
                return false;
            if (hits[last].finger == hits[last - 1].finger)
                return false;
            return IsSameGap(gapsMs[next], OwnGapMs(gapsMs, next), parameters);
        }

        // Lets a passage start at the last hit of the passage before it where the two share that hit.
        void ShareLastHits(std::vector<ReadingPassage> &passages, const std::vector<OneHandNote> &hits,
                           const std::vector<double> &gapsMs, const ReadingParameters &parameters)
        {
            for (std::size_t index = 0; index + 1 < passages.size(); ++index)
            {
                if (!IsSharedWithTheNext(hits, gapsMs, passages[index].hits, parameters))
                    continue;
                --passages[index + 1].hits.first;
                ++passages[index + 1].hits.count;
            }
        }

        // The hits of `range` cut where the colour changes.
        std::vector<HitRange> RunsOf(const HitRange &range, const std::vector<OneHandNote> &hits)
        {
            std::vector<HitRange> runs;
            for (std::size_t index = range.first; index < range.first + range.count; ++index)
            {
                if (index > range.first && hits[index].finger == hits[index - 1].finger)
                {
                    ++runs.back().count;
                    continue;
                }
                runs.push_back({.first = index, .count = 1});
            }
            return runs;
        }

        // The runs of one passage and what cutting them into groups needs.
        struct Cutting
        {
            const std::vector<OneHandNote> &hits;
            const ReadingParameters &parameters;
            const std::vector<HitRange> &runs;
            // True when the last run is one hit that the passage after this one holds and reads too.
            bool sharesLast{};
        };

        // Runs [first, last] of a passage, read as one group.
        struct RunGroup
        {
            std::size_t first{};
            std::size_t last{};
        };

        ReadingKind KindOf(const std::vector<HitRange> &runs, const RunGroup &group)
        {
            if (group.first == group.last)
                return ReadingKind::Run;
            const bool areSingle = runs[group.first].count == 1 && runs[group.last].count == 1;
            return areSingle ? ReadingKind::Turns : ReadingKind::Bundle;
        }

        // The reads `group` asks for when it repeats nothing.
        double PlainReads(const Cutting &cutting, const RunGroup &group)
        {
            const auto &parameters = cutting.parameters;
            const auto kind = KindOf(cutting.runs, group);
            if (kind == ReadingKind::Run)
                return 1.0;
            if (kind == ReadingKind::Turns)
                return parameters.turnReads;
            const std::size_t firstCount = cutting.runs[group.first].count, lastCount = cutting.runs[group.last].count;
            const std::size_t notes = firstCount + lastCount;
            double reads = parameters.bundleReads;
            if (notes % 2 == 1)
                reads += parameters.oddBundleReads;
            // A run that is read with one note is as easy at any length; two runs get harder as they get longer.
            constexpr std::size_t LeastLongRun = 2;
            if (std::min(firstCount, lastCount) >= LeastLongRun)
                reads += parameters.longBundleReads *
                         std::max(0.0, static_cast<double>(notes) - parameters.freeBundleNotes);
            return reads;
        }

        // True when `group` is only the hit that the next passage reads: this passage leaves it to that one.
        bool IsLeftToTheNext(const Cutting &cutting, const RunGroup &group)
        {
            return cutting.sharesLast && group.first == group.last && group.first + 1 == cutting.runs.size();
        }

        // What `group` adds to the reads of a cut before the shares for coming again.
        double CutReads(const Cutting &cutting, const RunGroup &group)
        {
            return IsLeftToTheNext(cutting, group) ? 0.0 : PlainReads(cutting, group);
        }

        // For every run, the last run of the single notes that follow each other from it on; the run itself when
        // it has more notes or the run after it has.
        std::vector<std::size_t> LastSingles(const std::vector<HitRange> &runs)
        {
            std::vector<std::size_t> last(runs.size());
            for (std::size_t index = runs.size(); index-- > 0;)
            {
                const bool hasNext = index + 1 < runs.size();
                const bool goesOn = runs[index].count == 1 && hasNext && runs[index + 1].count == 1;
                last[index] = goesOn ? last[index + 1] : index;
            }
            return last;
        }

        // The runs a group that starts at run `first` may end at.
        // Alone: a run of two or more notes anywhere, a single note only as the first or the last group of the
        // passage, and not right before a shared last hit, which it has to be read with.
        // With the run after it: a bundle, or two notes that take turns.
        // More notes that take turns: the longest stretch of pairs, or all of them up to the end of the passage
        // when that is an odd number.
        std::vector<std::size_t> LastRunChoices(const Cutting &cutting, const std::vector<std::size_t> &lastSingles,
                                                std::size_t first)
        {
            const std::size_t count = cutting.runs.size();
            const bool isSingle = cutting.runs[first].count == 1;
            const bool isBesideShared = cutting.sharesLast && first + 2 == count;
            const bool opens = first == 0 && !isBesideShared;
            std::vector<std::size_t> choices;
            if (!isSingle || opens || first + 1 == count)
                choices.push_back(first);
            if (first + 1 < count)
                choices.push_back(first + 1);
            if (!isSingle)
                return choices;
            constexpr std::size_t LeastPairs = 2, LeastOddNotes = 3;
            const std::size_t singles = lastSingles[first] - first + 1, pairs = singles / 2;
            if (pairs >= LeastPairs)
                choices.push_back(first + 2 * pairs - 1);
            const bool reachesEnd = lastSingles[first] + 1 == count;
            if (reachesEnd && singles % 2 == 1 && singles >= LeastOddNotes)
                choices.push_back(lastSingles[first]);
            return choices;
        }

        // The hits of runs [first, end).
        HitRange HitsOf(const std::vector<HitRange> &runs, std::size_t first, std::size_t end)
        {
            const std::size_t firstHit = runs[first].first;
            const std::size_t endHit = end < runs.size() ? runs[end].first : runs.back().first + runs.back().count;
            return {.first = firstHit, .count = endHit - firstHit};
        }

        // True when the two ranges hold as many hits of the same colours in the same order.
        bool HoldSameNotes(const std::vector<OneHandNote> &hits, const HitRange &range, const HitRange &other)
        {
            if (range.count != other.count)
                return false;
            for (std::size_t offset = 0; offset < range.count; ++offset)
            {
                if (hits[range.first + offset].finger != hits[other.first + offset].finger)
                    return false;
            }
            return true;
        }

        // A run that starts a group before the one that is being cut. Empty when there is no such group.
        using EarlierStart = std::optional<std::size_t>;

        // The least reads of the runs from a run on, and the run its first group ends at to get them.
        struct Pick
        {
            double reads{};
            std::size_t lastRun{};
        };

        // For the starts of the two groups before a run: the pick from that run on.
        using Picks = std::map<std::pair<EarlierStart, EarlierStart>, Pick>;

        // What a cut is told from another by.
        constexpr double CutTolerance = 1e-9;

        // The share of its reads that the group of runs [first, last] counts as in a cut: less when it holds the
        // same notes as the group before it, or as the one before that.
        double AgainShare(const Cutting &cutting, const RunGroup &group, EarlierStart before, EarlierStart twoBefore)
        {
            const auto notes = HitsOf(cutting.runs, group.first, group.last + 1);
            if (before && HoldSameNotes(cutting.hits, notes, HitsOf(cutting.runs, *before, group.first)))
                return cutting.parameters.againShare;
            if (twoBefore && HoldSameNotes(cutting.hits, notes, HitsOf(cutting.runs, *twoBefore, *before)))
                return cutting.parameters.againBeforeShare;
            return 1.0;
        }

        // The states a cut can be in right before run `at`: the starts of the groups that can end there.
        std::vector<EarlierStart> StartsBefore(const std::vector<std::vector<std::size_t>> &starts, EarlierStart at)
        {
            if (!at || *at == 0)
                return {std::nullopt};
            return {starts[*at].begin(), starts[*at].end()};
        }

        // The pick from run `first` on, when the two groups before it start at `before` and `twoBefore`. `best`
        // holds the picks from every later run on. Of equal reads the longer first group is taken.
        Pick BestPick(const Cutting &cutting, const std::vector<Picks> &best, const std::vector<std::size_t> &choices,
                      std::size_t first, EarlierStart before, EarlierStart twoBefore)
        {
            std::optional<Pick> pick;
            for (const std::size_t last : choices)
            {
                const RunGroup group{.first = first, .last = last};
                const double own = CutReads(cutting, group) * AgainShare(cutting, group, before, twoBefore);
                const double reads = own + best[last + 1].at({first, before}).reads;
                const bool isLess = !pick || reads < pick->reads - CutTolerance;
                const bool isLongerTie = pick && std::abs(reads - pick->reads) <= CutTolerance && last > pick->lastRun;
                if (isLess || isLongerTie)
                    pick = Pick{.reads = reads, .lastRun = last};
            }
            return *pick;
        }

        // The groups of one passage that ask for the fewest reads.
        std::vector<RunGroup> LeastReads(const Cutting &cutting)
        {
            const std::size_t count = cutting.runs.size();
            const auto lastSingles = LastSingles(cutting.runs);
            // choices[run]: where a group from the run may end. starts[run]: where a group that ends right before
            // the run may start.
            std::vector<std::vector<std::size_t>> choices(count), starts(count + 1);
            for (std::size_t first = 0; first < count; ++first)
            {
                choices[first] = LastRunChoices(cutting, lastSingles, first);
                for (const std::size_t last : choices[first])
                    starts[last + 1].push_back(first);
            }
            std::vector<Picks> best(count + 1);
            for (std::size_t at = count + 1; at-- > 0;)
            {
                for (const auto before : StartsBefore(starts, at))
                {
                    for (const auto twoBefore : StartsBefore(starts, before))
                        best[at][{before, twoBefore}] =
                            at == count ? Pick{} : BestPick(cutting, best, choices[at], at, before, twoBefore);
                }
            }
            std::vector<RunGroup> groups;
            EarlierStart before, twoBefore;
            for (std::size_t at = 0; at < count;)
            {
                const std::size_t last = best[at].at({before, twoBefore}).lastRun;
                groups.push_back({.first = at, .last = last});
                twoBefore = before;
                before = at;
                at = last + 1;
            }
            return groups;
        }

        // Adds the groups of passage `passage`. `sharesLast` says that its last hit is the first of the passage
        // after it; a group that is only that hit is left out, since that passage reads it.
        void AppendGroups(std::vector<ReadingGroup> &groups, const HitRange &passage, std::size_t index,
                          bool sharesLast, const std::vector<OneHandNote> &hits, const ReadingParameters &parameters)
        {
            const auto runs = RunsOf(passage, hits);
            const Cutting cutting{hits, parameters, runs, sharesLast};
            for (const auto &group : LeastReads(cutting))
            {
                if (IsLeftToTheNext(cutting, group))
                    continue;
                const auto kind = KindOf(runs, group);
                groups.push_back({.hits = HitsOf(runs, group.first, group.last + 1),
                                  .passage = index,
                                  .kind = kind,
                                  .firstRunCount = kind == ReadingKind::Bundle ? runs[group.first].count : 0,
                                  .plainReads = PlainReads(cutting, group)});
            }
        }

        // Fills the groups of `tree`, whose passages must be there.
        void FillGroups(ReadingTree &tree, const std::vector<OneHandNote> &hits, const ReadingParameters &parameters)
        {
            for (std::size_t index = 0; index < tree.passages.size(); ++index)
            {
                auto &passage = tree.passages[index];
                const std::size_t last = passage.hits.first + passage.hits.count - 1;
                const bool hasNext = index + 1 < tree.passages.size();
                const bool sharesLast = hasNext && tree.passages[index + 1].hits.first == last;
                passage.firstGroup = tree.groups.size();
                AppendGroups(tree.groups, passage.hits, index, sharesLast, hits, parameters);
                passage.groupCount = tree.groups.size() - passage.firstGroup;
            }
        }

        // The tree, from the top down: the gaps cut the chart into passages, and each passage is cut into the
        // groups that ask for the fewest reads.
        ReadingTree Tree(const std::vector<OneHandNote> &hits, const std::vector<double> &gapsMs,
                         const ReadingParameters &parameters)
        {
            ReadingTree tree;
            tree.passages = Passages(gapsMs, parameters);
            ShareLastHits(tree.passages, hits, gapsMs, parameters);
            FillGroups(tree, hits, parameters);
            return tree;
        }

        // The gap before the first hit of group `at`. Empty for the first hit of the chart.
        std::optional<double> LeadMs(const Reading &reading, std::size_t at)
        {
            const std::size_t first = reading.tree.groups[at].hits.first;
            if (first == 0)
                return std::nullopt;
            return reading.gapsMs[first];
        }

        // The gap between the hits of group `at`, which is the gap of its passage. Empty when it has one hit.
        std::optional<double> InnerMs(const Reading &reading, std::size_t at)
        {
            const auto &hits = reading.tree.groups[at].hits;
            if (hits.count < 2)
                return std::nullopt;
            return reading.gapsMs[hits.first + 1];
        }

        // True when group `at` is the first of its passage.
        bool OpensPassage(const Reading &reading, std::size_t at)
        {
            return reading.tree.passages[reading.tree.groups[at].passage].firstGroup == at;
        }

        // An empty gap (no gap inside a single note) is the same as any gap.
        bool IsSameGap(const std::optional<double> &first, const std::optional<double> &second,
                       const ReadingParameters &parameters)
        {
            if (!first || !second)
                return true;
            return IsSameGap(*first, *second, parameters);
        }

        // True when groups `at` and `earlier` are in one passage, or at the same place in passages of as many
        // groups: a passage is seen as a whole, so across passages only whole passages come again. A note that
        // stands alone is not repeated by the first note of a run, and d k is not repeated by the start of d k d d.
        bool AreAlikePlaced(const ReadingTree &tree, std::size_t at, std::size_t earlier)
        {
            const auto &passage = tree.passages[tree.groups[at].passage];
            const auto &other = tree.passages[tree.groups[earlier].passage];
            return passage.groupCount == other.groupCount && at - passage.firstGroup == earlier - other.firstGroup;
        }

        // Whether a group that repeats may have more or fewer hits than the group it repeats.
        enum class Tail
        {
            Same,
            MayDiffer,
        };

        // True when groups `at` and `earlier` are of one kind, start with the same colour and have as many hits;
        // bundles also have as many hits in their first run. With Tail::MayDiffer one of them may have more hits:
        // all of the shorter one is there at the start of the longer one (k k d d d after k k d d). Groups of
        // different kinds are not alike.
        bool StartsLike(const Reading &reading, std::size_t at, std::size_t earlier, Tail tail)
        {
            const auto &group = reading.tree.groups[at], &other = reading.tree.groups[earlier];
            if (tail == Tail::Same && group.hits.count != other.hits.count)
                return false;
            if (group.kind != other.kind || group.firstRunCount != other.firstRunCount)
                return false;
            return reading.hits[group.hits.first].finger == reading.hits[other.hits.first].finger;
        }

        // True when group `at` has the shape of the group `length` before it: the same colour, the same gap
        // between its hits and a like place in its passage. With Tail::MayDiffer it may have more or fewer hits:
        // k k d d d comes after k k d d as k k d d again, and k k d d after it too.
        bool RepeatsShape(const Reading &reading, std::size_t at, std::size_t length, Tail tail)
        {
            if (at < length || at >= reading.tree.groups.size())
                return false;
            const auto &groups = reading.tree.groups;
            const bool together = groups[at].passage == groups[at - length].passage;
            if (!together && !AreAlikePlaced(reading.tree, at, at - length))
                return false;
            if (!StartsLike(reading, at, at - length, tail))
                return false;
            return IsSameGap(InnerMs(reading, at), InnerMs(reading, at - length), reading.parameters);
        }

        // True when group `at` also comes after the same gap as the group `length` before it. The first group of
        // the chart comes after no gap, which is not the same as any.
        bool Repeats(const Reading &reading, std::size_t at, std::size_t length, Tail tail)
        {
            if (!RepeatsShape(reading, at, length, tail))
                return false;
            const auto leadMs = LeadMs(reading, at), earlierMs = LeadMs(reading, at - length);
            if (!leadMs || !earlierMs)
                return false;
            return IsSameGap(*leadMs, *earlierMs, reading.parameters);
        }

        // True when group `at` has the shape of the group `length` before it, which starts the unit when it
        // comes the first time, and the two need not come after the same gap: the gap before the first unit
        // (a rest, say) is not part of what repeats. Inside one passage that is the start of the passage;
        // across passages it is the start of a passage that starts a unit that has not come again yet. From the
        // third time on the gap before the unit is known and has to be the same (Repeats).
        bool RepeatsOpening(const Reading &reading, const RepeatCounts &counts, std::size_t at, std::size_t length,
                            Tail tail)
        {
            if (!RepeatsShape(reading, at, length, tail) || !OpensPassage(reading, at - length))
                return false;
            const auto &groups = reading.tree.groups;
            if (groups[at].passage == groups[at - length].passage)
                return true;
            return counts[length][at - length] == 0;
        }

        // True when group `first` starts a unit that comes again: it repeats the group `length` before it, or the
        // start of the first unit (RepeatsOpening).
        bool StartsAgain(const Reading &reading, const RepeatCounts &counts, std::size_t first, std::size_t length,
                         Tail tail)
        {
            return Repeats(reading, first, length, tail) || RepeatsOpening(reading, counts, first, length, tail);
        }

        // True when the `length` groups from `first` on come again as a unit: each repeats the group `length`
        // before it. The last of them may be longer or shorter than the group it repeats: the shorter of the two
        // units is all there at the start of the other, and when its last colour is read they look the same.
        bool IsUnitAgain(const Reading &reading, const RepeatCounts &counts, std::size_t first, std::size_t length)
        {
            if (length == 1)
                return StartsAgain(reading, counts, first, length, Tail::MayDiffer);
            const std::size_t last = first + length - 1;
            for (std::size_t at = first + 1; at < last; ++at)
            {
                if (!Repeats(reading, at, length, Tail::Same))
                    return false;
            }
            return StartsAgain(reading, counts, first, length, Tail::Same) &&
                   Repeats(reading, last, length, Tail::MayDiffer);
        }

        // The longest unit, in groups, that the period graph still lets repeat.
        std::size_t LongestPeriod(const ReadingParameters &parameters)
        {
            return static_cast<std::size_t>(std::ceil(parameters.repeatFullPoints)) - 1;
        }

        // True when the last group of the unit of `length` groups from `first` on has fewer hits than the group it
        // repeats.
        bool EndsShorter(const ReadingTree &tree, std::size_t first, std::size_t length)
        {
            const std::size_t last = first + length - 1;
            return tree.groups[last].hits.count < tree.groups[last - length].hits.count;
        }

        // How many times in a row every unit has come again whole. A unit counts the times of the unit right
        // before it only: what another unit, cut at another group, has come again is not handed on. A unit that
        // ends shorter than the one before it starts the count anew: it repeats that unit, not the ones before.
        RepeatCounts CountUnits(const Reading &reading)
        {
            const std::size_t groupCount = reading.tree.groups.size();
            RepeatCounts counts(LongestPeriod(reading.parameters) + 1, std::vector<std::size_t>(groupCount));
            for (std::size_t length = 1; length < counts.size(); ++length)
            {
                for (std::size_t first = length; first < groupCount; ++first)
                {
                    if (!IsUnitAgain(reading, counts, first, length))
                        continue;
                    const bool isNewCount = EndsShorter(reading.tree, first, length);
                    counts[length][first] = isNewCount ? 1 : counts[length][first - length] + 1;
                }
            }
            return counts;
        }

        // How many times the unit of `length` groups that group `index` is in has come again: the most of the
        // units of that length that hold the group.
        std::size_t TimesAgain(const std::vector<std::size_t> &counts, std::size_t index, std::size_t length)
        {
            std::size_t most = 0;
            for (std::size_t back = 0; back < std::min(length, index + 1); ++back)
                most = std::max(most, counts[index - back]);
            return most;
        }

        // The repeat that leaves the least of the read of group `index`: units of 1, 2, ... groups, as long as the
        // period stays short enough for the period graph.
        Repeat RepeatOf(const ReadingParameters &parameters, const RepeatCounts &counts, std::size_t index)
        {
            Repeat best;
            for (std::size_t length = 1; length < counts.size(); ++length)
            {
                const std::size_t count = TimesAgain(counts[length], index, length);
                if (count == 0)
                    continue;
                const double share = RepeatedShare(static_cast<double>(length), count, parameters);
                if (share < best.share)
                    best = {.share = share, .period = length, .count = count};
            }
            return best;
        }

    } // namespace

    namespace
    {
        bool IsRepeatGraphUsable(const ReadingParameters &parameters)
        {
            const bool graph =
                parameters.repeatFreePoints >= 0.0 && parameters.repeatFullPoints > parameters.repeatFreePoints;
            const bool shape = parameters.repeatCurve > 0.0 && parameters.repeatBend > 0.0;
            const bool arrival = parameters.repeatArrivalScale > 0.0 && parameters.repeatArrivalPower >= 0.0;
            return graph && shape && arrival;
        }

        bool AreGroupReadsUsable(const ReadingParameters &parameters)
        {
            const bool reads = parameters.turnReads > 0.0 && parameters.bundleReads > 0.0;
            const bool more = parameters.oddBundleReads >= 0.0 && parameters.longBundleReads >= 0.0;
            const bool again = parameters.againShare >= 0.0 && parameters.againBeforeShare >= 0.0;
            return reads && more && again;
        }
    } // namespace

    bool AreUsable(const ReadingParameters &parameters)
    {
        const bool gaps = parameters.sameGapRatio >= 1.0 && parameters.freeBundleNotes >= 0.0;
        return gaps && IsRepeatGraphUsable(parameters) && AreGroupReadsUsable(parameters);
    }

    double RepeatShare(double periodPoints, const ReadingParameters &parameters)
    {
        if (periodPoints <= parameters.repeatFreePoints)
            return 0.0;
        if (periodPoints >= parameters.repeatFullPoints)
            return 1.0;
        const double room = parameters.repeatFullPoints - parameters.repeatFreePoints;
        return std::log1p(parameters.repeatCurve * (periodPoints - parameters.repeatFreePoints)) /
               std::log1p(parameters.repeatCurve * room);
    }

    double RepeatArrival(double periodPoints, const ReadingParameters &parameters)
    {
        const double period = std::max(periodPoints, parameters.repeatFreePoints);
        return parameters.repeatArrivalScale * std::pow(period, parameters.repeatArrivalPower);
    }

    double RepeatedShare(double periodPoints, std::size_t repeats, const ReadingParameters &parameters)
    {
        const double least = RepeatShare(periodPoints, parameters);
        const double way = static_cast<double>(repeats) / RepeatArrival(periodPoints, parameters);
        if (way >= 1.0)
            return least;
        return least + (1.0 - least) * std::pow(1.0 - way, parameters.repeatBend);
    }

    double ReadShare(std::size_t, std::size_t count)
    {
        return 1.0 / static_cast<double>(count);
    }

    namespace
    {
        // Shares the reads and the speed of reading point `point` among the hits [point, end), which are read with it.
        void ShareAmongHits(ReadingResult &result, std::size_t point, std::size_t end, double pointSpeed)
        {
            const std::size_t count = end - point;
            for (std::size_t hit = point; hit < end; ++hit)
            {
                const double share = ReadShare(hit - point, count);
                auto &note = result.notes[hit];
                note.reads = result.notes[point].cost * share;
                note.speed = pointSpeed * share * static_cast<double>(count);
                result.peakSpeed = std::max(result.peakSpeed, note.speed);
            }
        }

        // The speed of group `group`: its reads over its time as an 8th-note BPM. The time runs from its first hit
        // to the first hit after its last one. 0 for a group that ends the chart.
        double SpeedOf(const ReadingGroup &group, const std::vector<OneHandNote> &hits)
        {
            const std::size_t next = group.hits.first + group.hits.count;
            if (next >= hits.size())
                return 0.0;
            const double timeMs = Milliseconds(hits[next].time) - Milliseconds(hits[group.hits.first].time);
            return group.reads * EighthGapMsAtOneBpm / std::max(timeMs, ShortestGapMs);
        }

        // Fills what every hit carries of its reading point, whose costs must be there.
        void FillShares(const std::vector<OneHandNote> &hits, ReadingResult &result)
        {
            const auto &groups = result.tree.groups;
            for (std::size_t index = 0; index < groups.size(); ++index)
            {
                const std::size_t point = groups[index].hits.first;
                const std::size_t end = index + 1 < groups.size() ? groups[index + 1].hits.first : hits.size();
                ShareAmongHits(result, point, end, SpeedOf(groups[index], hits));
            }
        }
    } // namespace

    ReadingResult MeasureReading(const std::vector<OneHandNote> &hits, const ReadingParameters &parameters)
    {
        ReadingResult result;
        result.notes.resize(hits.size());
        const auto gapsMs = GapsMs(hits);
        result.tree = Tree(hits, gapsMs, parameters);
        const Reading reading{hits, parameters, gapsMs, result.tree};
        const auto counts = CountUnits(reading);
        for (std::size_t index = 0; index < result.tree.groups.size(); ++index)
        {
            const auto repeat = RepeatOf(parameters, counts, index);
            auto &group = result.tree.groups[index];
            group.repeatPeriod = repeat.period;
            group.repeatCount = repeat.count;
            group.reads = group.plainReads * repeat.share;
            for (std::size_t hit = group.hits.first; hit < group.hits.first + group.hits.count; ++hit)
                result.notes[hit].group = index;
            auto &note = result.notes[group.hits.first];
            note.isReadingPoint = true;
            note.plainCost = group.plainReads;
            note.cost = group.reads;
            result.plainReads += note.plainCost;
            result.reads += note.cost;
        }
        FillShares(hits, result);
        return result;
    }
} // namespace rhythm_difficulty
