#pragma once
#include "OneHandDifficulty.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace rhythm_difficulty
{
    // The numbers of the reading model.
    // Notes are seen together only when they come at one even gap: such notes are a passage. Where two gaps meet,
    // the note between them belongs to the shorter one, so in d d k . . k . . k k d d d the first kat ends the
    // three notes, the second kat stands alone and the third kat starts the notes after it. A note that ends a
    // passage with a change of colour, when the gap after it is the gap of the notes after it, is where the rhythm
    // changes: the passage after it is read from that note too, so the two passages share it (d d d k . d . k is
    // d d d / k d k, the first passage leaving the kat to the second or reading it as well).
    // A swing (a long and a short gap taking turns) has no rule of its own: when its two gaps are the same gap
    // it is one passage, otherwise it is cut at every long gap.
    // Inside a passage the notes of one colour that follow each other are a run, and a run is never cut. A passage
    // is read in groups: one run (ReadingKind::Run), two runs read as one (ReadingKind::Bundle), or single notes
    // that follow each other with the two colours taking turns (ReadingKind::Turns). A run of one note stands
    // alone only as the first or the last group of its passage, so groups that follow each other start with the
    // same colour, and that colour changes only at a run of two or more notes that stands alone. Of all the ways
    // to cut a passage like that, the one that asks for the fewest reads is taken.
    // The result is at which notes a judgement is needed and how much of one, and how fast those judgements come.
    struct ReadingParameters
    {
        // The period graph. When the same groups come again right after themselves, with the same gaps, a read
        // falls towards a share of a read that depends on the period: the number of reads (groups) in the unit
        // that repeats, so d d d d k is a period of 2 and d d . d k is 3. Up to `repeatFreePoints` the share is 0
        // (in the end it need not be read), from `repeatFullPoints` on it is 1 (repeating does not help).
        double repeatFreePoints{2.0};
        double repeatFullPoints{8.0};
        // How much the graph between the two bulges up and to the left: the share is
        // ln(1 + curve * (period - free)) / ln(1 + curve * (full - free)). Close to 0 is a straight line.
        double repeatCurve{10.0};
        // How fast a read falls to that share. A unit gets there when it has come again
        // repeatArrivalScale * period ^ repeatArrivalPower times: the square of its period, so 4 times at two
        // reads and 25 times at five. A unit of fewer than `repeatFreePoints` reads takes as long as one of
        // `repeatFreePoints`. On the way the part above the share that is left is
        // (1 - repeats / arrival) ^ repeatBend: 1 is a straight line, more bulges down and to the left.
        // A unit of two reads goes 1, 0.56, 0.25, 0.06, 0.
        double repeatArrivalScale{1.0};
        double repeatArrivalPower{2.0};
        double repeatBend{2.0};
        // Two gaps are the same gap when the longer is at most this many times the shorter.
        double sameGapRatio{1.15};
        // The reads of a group, as multiples of reading one run once (1 read).
        // Single notes that take turns (ReadingKind::Turns).
        double turnReads{1.1};
        // Two runs read as one (ReadingKind::Bundle) ...
        double bundleReads{1.5};
        // ... and more when the bundle has an odd number of notes ...
        double oddBundleReads{0.1};
        // ... and, when both runs have two or more notes, this much more for every note over `freeBundleNotes`.
        double longBundleReads{0.5};
        double freeBundleNotes{4.0};
        // While a passage is cut, a group that holds the same notes as the group before it counts as this share of
        // its reads, and one that holds the same notes as the group before that as `againBeforeShare`: a cut that
        // repeats is preferred. The reads of the groups that come out are not changed by these two; what a repeat
        // takes off them is the period graph's.
        double againShare{0.5};
        double againBeforeShare{0.75};
    };

    // False when the repeat graph has no room between its ends, a number would divide by zero or a group would ask
    // for no read or fewer reads than none.
    [[nodiscard]] bool AreUsable(const ReadingParameters &parameters);

    // The share of a read that a unit of `periodPoints` reads falls to however often it repeats, read from the
    // period graph. `parameters` must be usable.
    [[nodiscard]] double RepeatShare(double periodPoints, const ReadingParameters &parameters);

    // How many times a unit of `periodPoints` reads has to come again for its reads to get to RepeatShare.
    [[nodiscard]] double RepeatArrival(double periodPoints, const ReadingParameters &parameters);

    // The share of a read that is left when such a unit has come again `repeats` times: 1 at 0, RepeatShare
    // from RepeatArrival on.
    [[nodiscard]] double RepeatedShare(double periodPoints, std::size_t repeats, const ReadingParameters &parameters);

    // The reads of a reading point are shared among the hits up to the next reading point, its own hit included.
    // This is the part of hit `position` (from 0) of `count` such hits; the parts of one reading point add up to 1.
    // Every hit gets the same part: d d d read once is 0.33, 0.33, 0.33. Change the sharing here.
    [[nodiscard]] double ReadShare(std::size_t position, std::size_t count);

    // `count` hits in a row, from hit `first` on.
    struct HitRange
    {
        std::size_t first{};
        std::size_t count{};
    };

    enum class ReadingKind
    {
        // Hits of one colour that follow each other (one hit too).
        Run,
        // Single hits that follow each other with the two colours taking turns: k d, k d k, d k d k.
        Turns,
        // Two runs read as one: k d d, d d k, k k d d.
        Bundle,
    };

    // Hits of one passage that are read at once.
    struct ReadingGroup
    {
        HitRange hits;
        // The passage it is in, as an index into ReadingTree::passages.
        std::size_t passage{};
        ReadingKind kind{ReadingKind::Run};
        // The hits of the first of the two runs of a bundle. 0 for the other kinds.
        std::size_t firstRunCount{};
        // The period of the repeat it is part of, in reads (groups). 0 when it repeats nothing.
        std::size_t repeatPeriod{};
        // How many times its unit has come again by now. 0 when it repeats nothing.
        std::size_t repeatCount{};
        // The reads it asks for when it repeats nothing: 1 for a run, ReadingParameters::turnReads for hits that
        // take turns, and for a bundle ReadingParameters::bundleReads and what its length adds.
        double plainReads{1.0};
        // `plainReads` times the share that is left after that many repeats.
        double reads{1.0};
    };

    // Hits that follow each other at one even gap. Its last hit may be the first hit of the passage after it.
    struct ReadingPassage
    {
        HitRange hits;
        // Its groups, as a range of ReadingTree::groups.
        std::size_t firstGroup{};
        std::size_t groupCount{};
    };

    // The hits cut up the way they are seen, as a tree: the chart is cut into passages by the gaps and a passage
    // into groups by the fewest reads. Both levels list their nodes in the order of the hits and a passage names
    // its groups as a range. Nothing is compared or read together across a passage; a hit that two passages share
    // is in the last group of the first one when that group reads it too, and always starts a group of the second.
    struct ReadingTree
    {
        std::vector<ReadingPassage> passages;
        std::vector<ReadingGroup> groups;
    };

    // What the reading model asks for at one hit.
    struct ReadingNote
    {
        // The group the hit is read in, as an index into ReadingTree::groups. For a hit that two groups hold, the
        // one it starts.
        std::size_t group{};
        // True at the first hit of a group: the reads of the group are asked for there.
        bool isReadingPoint{};
        // At a reading point the reads of its group, without (`plainCost`) and with repeats (`cost`). 0 at the
        // other hits, which are read with it.
        double plainCost{};
        double cost{};
        // The part of those reads that this hit carries (ReadShare): the reads of the reading point before it,
        // shared among the hits up to the next reading point.
        double reads{};
        // The reading speed, built like the speed of a note, as an 8th-note BPM: the reads of the group times
        // 30000 over the time of the group in ms, which runs from its first hit to the first hit after its last
        // one. Reading points that ask for one read each at the 8th notes of BPM 100 are 100. Every hit up to the
        // next reading point has the speed of its reading point, times its part of the reads over an even part.
        // 0 in the last group of the chart, which has no hit after it.
        double speed{};
    };

    struct ReadingResult
    {
        ReadingTree tree;
        // One per hit, in the order of the hits.
        std::vector<ReadingNote> notes;
        // The reads of the whole chart, without and with repeats.
        double plainReads{};
        double reads{};
        // The highest reading speed of the chart.
        double peakSpeed{};
    };

    // Reads the colours and times of `hits` (the hits MeasureOneHand made). `parameters` must be usable.
    [[nodiscard]] ReadingResult MeasureReading(const std::vector<OneHandNote> &hits,
                                               const ReadingParameters &parameters);
} // namespace rhythm_difficulty
