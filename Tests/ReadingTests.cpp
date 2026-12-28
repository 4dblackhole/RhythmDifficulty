#include "ReadingTests.h"
#include "OneHandDifficulty.h"
#include "ParameterFile.h"
#include "ReadingDifficulty.h"
#include "ReportWriter.h"
#include <array>
#include <cmath>
#include <format>
#include <sstream>
#include <string>
#include <string_view>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    // 16th notes at BPM 250: the gap of the patterns the cuts were written down for.
    constexpr double FastSlotMs = 60.0;

    ReadingResult Read(const std::vector<ChartNote> &notes, const ReadingParameters &parameters = {})
    {
        return MeasureReading(MeasureOneHand({"Taiko", notes}, {}).notes, parameters);
    }

    const ReadingGroup &GroupOf(const ReadingResult &result, std::size_t hit)
    {
        return result.tree.groups[result.notes[hit].group];
    }

    // The colours of `notes` with a slash before every reading point but the first: how the chart is read.
    std::string Cut(const std::vector<ChartNote> &notes, const ReadingResult &result)
    {
        std::string text;
        for (std::size_t index = 0; index < notes.size(); ++index)
        {
            if (index > 0 && result.notes[index].isReadingPoint)
                text += '/';
            text += notes[index].keyType == taiko_key::Don ? 'd' : 'k';
        }
        return text;
    }

    std::string CutOf(const std::vector<ChartNote> &notes, const ReadingParameters &parameters = {})
    {
        return Cut(notes, Read(notes, parameters));
    }

    // A pattern at one even gap and the way it is read.
    struct Sample
    {
        std::string_view pattern;
        std::string_view cut;
    };

    // The patterns the rule was settled on. Every one of them is cut the way that asks for the fewest reads.
    constexpr std::array Samples{
        Sample{"dkdkdkdk", "dkdkdkdk"},
        Sample{"dkdkdddkkdkkd", "dkdk/ddd/kkd/kkd"},
        Sample{"kdkkkdk", "kd/kkk/dk"},
        Sample{"kdddkdddkdk", "kddd/kddd/kdk"},
        Sample{"dddkkdkkdkddkdkk", "ddd/kkd/kkd/kdd/kd/kk"},
        Sample{"kddkddkddkddk", "kdd/kdd/kdd/kdd/k"},
        Sample{"ddkddkddk", "ddk/ddk/ddk"},
        Sample{"dkkkd", "dkkk/d"},
        Sample{"ddkdkkk", "ddk/dkkk"},
        Sample{"ddkkddkk", "ddkk/ddkk"},
        Sample{"kddkkddk", "kdd/kkdd/k"},
        Sample{"dkdkdkd", "dkdkdkd"},
        Sample{"dkdkkdkd", "dk/dkk/dkd"},
        Sample{"ddkdkdkk", "dd/kdkd/kk"},
        Sample{"kdkkdkkdk", "kd/kkd/kkd/k"},
        Sample{"kdkddkdkdd", "kd/kdd/kd/kdd"},
        Sample{"dkkddkddkk", "dkk/ddk/ddkk"},
        Sample{"ddkdkkdkdd", "dd/kd/kk/dk/dd"},
        Sample{"kdkdkkdkdkk", "kdkd/kkd/kd/kk"},
        Sample{"kkdkddkdkkdkdd", "kk/dk/dd/kd/kk/dk/dd"},
        Sample{"kkddkkdd", "kkdd/kkdd"},
        Sample{"kkkkdddkkkkddd", "kkkk/ddd/kkkk/ddd"},
        Sample{"dddkkdddkk", "dddkk/dddkk"},
        Sample{"dddkdkkk", "dddk/dkkk"},
        Sample{"kdkdkddkddkdkkdd", "kdkd/kdd/kdd/kd/kkdd"},
        Sample{"kdddkkdkkkdkkkddkdddkkkdkkddk", "kddd/kk/dkkk/dkkk/dd/kddd/kkkd/kkdd/k"},
    };

    void APassageIsCutIntoTheFewestReads()
    {
        for (const auto &sample : Samples)
        {
            const auto cut = CutOf(Pattern(sample.pattern, 1, FastSlotMs));
            Check(cut == sample.cut, std::format("{} is read as {}, got {}", sample.pattern, sample.cut, cut));
        }
    }

    // One run is one read; notes that take turns, two runs read as one, an odd bundle and a long one ask for more.
    void AGroupAsksForReadsByItsKind()
    {
        const ReadingParameters parameters;
        const auto run = Read(Pattern("dddd", 1, FastSlotMs));
        Check(GroupOf(run, 0).kind == ReadingKind::Run && run.tree.groups.size() == 1, "Four dons are one run.");
        CheckNear(run.notes[0].cost, 1.0, 1e-12, "A run is one read");
        const auto turns = Read(Pattern("dkdk", 1, FastSlotMs));
        Check(GroupOf(turns, 0).kind == ReadingKind::Turns && turns.tree.groups.size() == 1, "d k d k takes turns.");
        CheckNear(turns.notes[0].cost, parameters.turnReads, 1e-12, "Notes that take turns");
        const auto odd = Read(Pattern("kdd", 1, FastSlotMs));
        Check(GroupOf(odd, 0).kind == ReadingKind::Bundle && GroupOf(odd, 0).firstRunCount == 1, "k d d is a bundle.");
        CheckNear(odd.notes[0].cost, parameters.bundleReads + parameters.oddBundleReads, 1e-12, "An odd bundle");
        CheckNear(Read(Pattern("kkdd", 1, FastSlotMs)).notes[0].cost, parameters.bundleReads, 1e-12, "k k d d");
        CheckNear(Read(Pattern("kddd", 1, FastSlotMs)).notes[0].cost, parameters.bundleReads, 1e-12,
                  "A single note and a run are as easy at any length");
        const auto longer = Read(Pattern("dddkkdddkk", 1, FastSlotMs));
        Check(GroupOf(longer, 0).hits.count == 5 && GroupOf(longer, 0).firstRunCount == 3, "d d d k k is one bundle.");
        CheckNear(longer.notes[0].plainCost,
                  parameters.bundleReads + parameters.oddBundleReads + parameters.longBundleReads, 1e-12,
                  "Five notes in two runs: odd, and one note over four");
        Check(CutOf(Pattern("kkkddd", 1, FastSlotMs)) == "kkk/ddd", "Six notes are read apart: two reads are fewer.");
    }

    void TheReadsOfAGroupAreAdjustable()
    {
        ReadingParameters dear;
        dear.bundleReads = 3.0;
        Check(CutOf(Pattern("kkdd", 1, FastSlotMs), dear) == "kk/dd", "A dear bundle is read as two runs.");
        ReadingParameters turn;
        turn.turnReads = 2.5;
        CheckNear(Read(Pattern("dkdk", 1, FastSlotMs), turn).notes[0].cost, 2.5, 1e-12, "turnReads");
        ReadingParameters even;
        even.oddBundleReads = 0.6;
        Check(CutOf(Pattern("ddkdkkk", 1, FastSlotMs), even) == "dd/kd/kkk", "A dear odd bundle is cut into even groups.");
        ReadingParameters flat;
        flat.longBundleReads = 0.0;
        Check(CutOf(Pattern("kkkddd", 1, FastSlotMs), flat) == "kkkddd", "Without the length a long bundle is taken.");
        ReadingParameters none;
        none.bundleReads = 0.0;
        Check(!AreUsable(none), "A bundle must ask for a read.");
    }

    // Small random numbers that are the same on every run.
    class Dice
    {
      public:
        [[nodiscard]] std::size_t Below(std::size_t count)
        {
            constexpr unsigned long long Multiplier = 6364136223846793005ULL, Increment = 1442695040888963407ULL;
            constexpr int HighBits = 33;
            state_ = state_ * Multiplier + Increment;
            return static_cast<std::size_t>(state_ >> HighBits) % count;
        }

      private:
        unsigned long long state_{7};
    };

    std::string RandomColours(Dice &dice, std::size_t count)
    {
        std::string colours;
        for (std::size_t index = 0; index < count; ++index)
            colours += dice.Below(2) == 0 ? 'd' : 'k';
        return colours;
    }

    // At one even gap a group starts only where the colour changes: a run is never cut.
    void ARunIsNeverCut()
    {
        Dice dice;
        for (int round = 0; round < 300; ++round)
        {
            const auto colours = RandomColours(dice, 1 + dice.Below(30));
            const auto result = Read(Pattern(colours, 1, FastSlotMs));
            for (std::size_t index = 1; index < colours.size(); ++index)
            {
                if (result.notes[index].isReadingPoint)
                    Check(colours[index] != colours[index - 1], "A group starts inside a run: " + colours);
            }
        }
    }

    // Whatever the gaps, every hit is read: the groups follow each other without a hole, and the reads the hits
    // carry add up to the reads of the chart.
    void EveryHitIsRead()
    {
        Dice dice;
        constexpr std::array GapsMs{60.0, 60.0, 60.0, 120.0, 90.0, 240.0};
        for (int round = 0; round < 300; ++round)
        {
            const std::size_t count = 2 + dice.Below(40);
            const auto colours = RandomColours(dice, count);
            std::vector<double> gapsMs;
            for (std::size_t index = 0; index + 1 < count; ++index)
                gapsMs.push_back(GapsMs[dice.Below(GapsMs.size())]);
            const auto result = Read(Gapped(colours, gapsMs));
            double carried = 0.0;
            for (const auto &note : result.notes)
                carried += note.reads;
            CheckNear(carried, result.reads, 1e-9, "The reads the hits carry");
            std::size_t end = 0;
            for (const auto &group : result.tree.groups)
            {
                Check(group.hits.first <= end, "A hit is in no group: " + colours);
                Check(group.hits.first + group.hits.count > end, "A group ends before the one before it: " + colours);
                end = group.hits.first + group.hits.count;
            }
            Check(end == count, "The last group ends at the last hit: " + colours);
        }
    }

    // d d d k at 60 ms, then d k at 120 ms: the rhythm changes at the kat, and what follows is read from it.
    void TheNoteWhereTheRhythmChangesIsSharedByTwoPassages()
    {
        const auto notes = Gapped("dddkdk", {60.0, 60.0, 60.0, 120.0, 120.0});
        const auto result = Read(notes);
        Check(Cut(notes, result) == "ddd/kdk", "d d d / k d k.");
        Check(result.tree.passages.size() == 2, "Two passages.");
        Check(result.tree.passages[0].hits.count == 4 && result.tree.passages[1].hits.first == 3,
              "Both passages hold the kat.");
        Check(result.tree.groups.size() == 2, "The first passage leaves the kat to the second.");
        CheckNear(result.notes[0].cost, 1.0, 1e-12, "The dons");
        CheckNear(result.notes[3].cost, ReadingParameters{}.turnReads, 1e-12, "k d k takes turns");
        CheckNear(result.notes[1].speed, 30000.0 / 180.0, 1e-9, "The dons last until the kat");

        // d k at 60 ms, then k d k at 120 ms: the first passage has to read its kat with the don, and the second
        // reads it again as the start of k k.
        const auto twice = Read(Gapped("dkkdk", {60.0, 120.0, 120.0, 120.0}));
        Check(twice.tree.groups.size() == 3, "d k, k k and d k.");
        Check(twice.tree.groups[0].hits.count == 2 && twice.tree.groups[1].hits.first == 1, "Two groups hold the kat.");
        Check(twice.notes[1].group == 1 && twice.notes[1].isReadingPoint, "The kat counts as the start of the second.");
        CheckNear(twice.notes[0].speed, ReadingParameters{}.turnReads * 30000.0 / 180.0, 1e-9,
                  "The time of d k runs to the hit after its kat");
        CheckNear(twice.notes[1].speed, 30000.0 / 240.0, 1e-9, "k k lasts until the don");

        const auto same = Gapped("ddddkd", {60.0, 60.0, 60.0, 120.0, 120.0});
        const auto apart = Read(same);
        Check(Cut(same, apart) == "dddd/kd", "No change of colour, nothing shared.");
        Check(apart.tree.passages[0].hits.count == 4 && apart.tree.passages[1].hits.first == 4, "The gaps cut it.");
    }

    void OnlyNotesAtOneGapAreSeenTogether()
    {
        // d d k . . k . . k k d d d d: the first kat ends d d k and starts k k with the second; the third starts
        // the notes after it.
        const auto notes = Gapped("ddkkkkdddd", {60.0, 60.0, 180.0, 180.0, 60.0, 60.0, 60.0, 60.0, 60.0});
        Check(CutOf(notes) == "dd/kk/kk/dddd", "dd / k k / kk / dddd.");
        const auto rest = Gapped("dddd", {60.0, 600.0, 60.0});
        const auto rested = Read(rest);
        Check(Cut(rest, rested) == "dd/dd", "A rest splits one colour.");
        CheckNear(rested.notes[2].cost, RepeatedShare(1.0, 1, {}), 1e-12, "The second d d comes again");
        CheckNear(rested.notes[0].speed, 30000.0 / 660.0, 1e-9, "The time of a group runs over the rest after it");
        // A swing whose two gaps are the same gap is one passage; otherwise it is cut at every long gap.
        Check(CutOf(Gapped("dkdkdkdk", {80.0, 70.0})) == "dkdkdkdk", "8:7 is one gap.");
        Check(CutOf(Gapped("dkdkdkdk", {120.0, 60.0})) == "d/kd/kd/k/dk", "2:1 is cut at the long gaps.");
    }

    // The period graph: 0 at two reads, 1 from eight reads on, bulging up between. A read gets there when its
    // unit has come again often enough, and a longer unit takes more repeats.
    void PeriodGraphRunsFromTwoToEightReads()
    {
        const ReadingParameters parameters;
        CheckNear(RepeatShare(1.0, parameters), 0.0, 1e-12, "One read");
        CheckNear(RepeatShare(2.0, parameters), 0.0, 1e-12, "Two reads");
        CheckNear(RepeatShare(3.0, parameters), std::log(11.0) / std::log(61.0), 1e-12, "Three reads");
        CheckNear(RepeatShare(8.0, parameters), 1.0, 1e-12, "Eight reads");
        CheckNear(RepeatShare(20.0, parameters), 1.0, 1e-12, "Past eight reads");
        const double straight = (5.0 - 2.0) / (8.0 - 2.0);
        Check(RepeatShare(5.0, parameters) > straight, "The graph lies above the straight line.");
        for (double period = 2.0; period < 8.0; period += 1.0)
            Check(RepeatShare(period + 1.0, parameters) > RepeatShare(period, parameters), "The graph only rises.");
        CheckNear(RepeatedShare(2.0, 0, parameters), 1.0, 1e-12, "Not come again yet");
        CheckNear(RepeatedShare(2.0, 1, parameters), 0.5625, 1e-12, "Come again once");
        CheckNear(RepeatedShare(2.0, 2, parameters), 0.25, 1e-12, "Come again twice: a quarter");
        CheckNear(RepeatedShare(2.0, 3, parameters), 0.0625, 1e-12, "Three times: close to nothing");
        CheckNear(RepeatedShare(2.0, 4, parameters), 0.0, 1e-12, "Four times: at the floor");
        CheckNear(RepeatedShare(1.0, 4, parameters), 0.0, 1e-12, "One read gets there as fast as two");
        CheckNear(RepeatArrival(2.0, parameters), 4.0, 1e-12, "Repeats to the floor at two reads");
        CheckNear(RepeatArrival(3.0, parameters), 9.0, 1e-12, "At three reads: the square of the period");
        CheckNear(RepeatArrival(5.0, parameters), 25.0, 1e-12, "At five reads");
        CheckNear(RepeatArrival(1.0, parameters), 4.0, 1e-12, "One read takes as long as two");
        const double least = RepeatShare(5.0, parameters);
        const double left = (18.0 / 25.0) * (18.0 / 25.0);
        CheckNear(RepeatedShare(5.0, 7, parameters), least + (1.0 - least) * left, 1e-12, "Five reads, seven repeats");
        CheckNear(RepeatedShare(5.0, 25, parameters), least, 1e-12, "It gets to its floor at 25 repeats");
        Check(RepeatedShare(5.0, 24, parameters) > least, "And not before.");
        for (std::size_t repeats = 0; repeats < 40; ++repeats)
            Check(RepeatedShare(4.0, repeats + 1, parameters) <= RepeatedShare(4.0, repeats, parameters), "It only falls.");
        CheckNear(RepeatedShare(8.0, 5, parameters), 1.0, 1e-12, "Eight reads do not fall");
    }

    // A group that comes again asks for less each time, down to the floor of its period.
    void AGroupThatComesAgainAsksForLess()
    {
        const ReadingParameters parameters;
        const auto bundles = Read(Pattern("ddkk", 5));
        Check(bundles.tree.groups.size() == 5, "d d k k is one bundle each time.");
        Check(GroupOf(bundles, 4).repeatPeriod == 1 && GroupOf(bundles, 4).repeatCount == 1, "A unit of one read.");
        for (std::size_t unit = 0; unit < 5; ++unit)
        {
            CheckNear(bundles.notes[unit * 4].plainCost, parameters.bundleReads, 1e-12, "Before repeats");
            CheckNear(bundles.notes[unit * 4].cost, parameters.bundleReads * RepeatedShare(1.0, unit, parameters), 1e-12,
                      "With repeats");
        }
        CheckNear(bundles.notes[16].cost, 0.0, 1e-12, "Nothing is read from the fourth repeat on");
        CheckNear(bundles.plainReads, 5.0 * parameters.bundleReads, 1e-12, "The reads before repeats");
        const auto odd = Read(Pattern("kdd", 3, 100.0));
        CheckNear(odd.notes[0].cost, 1.6, 1e-12, "k d d");
        CheckNear(odd.notes[3].cost, 0.9, 1e-12, "k d d again");
        CheckNear(odd.notes[6].cost, 0.4, 1e-12, "And once more");
        // Two runs that are read apart repeat as a unit of two reads.
        const auto apart = Read(Pattern("kkkkddd", 3, FastSlotMs));
        Check(GroupOf(apart, 7).repeatPeriod == 2, "k k k k / d d d is a period of two reads.");
        CheckNear(apart.notes[7].cost, RepeatedShare(2.0, 1, parameters), 1e-12, "The kats that come again");
    }

    void RepeatGraphIsAdjustable()
    {
        ReadingParameters flat;
        flat.repeatCurve = 0.5;
        CheckNear(RepeatShare(3.0, flat), std::log(1.5) / std::log(4.0), 1e-12, "A flatter graph at three reads");
        ReadingParameters wider;
        wider.repeatFreePoints = 3.0;
        CheckNear(RepeatedShare(3.0, 9, wider), 0.0, 1e-12, "Three reads fall all the way");
        ReadingParameters slower;
        slower.repeatArrivalScale = 2.0;
        CheckNear(Read(Pattern("ddkk", 8), slower).notes[4].cost, ReadingParameters{}.bundleReads * 0.765625, 1e-12,
                  "A later arrival falls more slowly");
        ReadingParameters straight;
        straight.repeatBend = 1.0;
        CheckNear(RepeatedShare(2.0, 1, straight), 0.75, 1e-12, "A bend of 1 is a straight line");
        ReadingParameters even;
        even.repeatArrivalPower = 0.0;
        CheckNear(RepeatArrival(6.0, even), 1.0, 1e-12, "A power of 0 is the same arrival for every period");
        ReadingParameters cubed;
        cubed.repeatArrivalPower = 3.0;
        CheckNear(RepeatArrival(3.0, cubed), 27.0, 1e-12, "A larger power keeps long units longer");

        std::istringstream text("repeat_curve = 3\nrepeat_free_points = 1\nrepeat_full_points = 12\n"
                                "repeat_arrival_scale = 6\nrepeat_bend = 1.5\nrepeat_arrival_power = 3\n"
                                "same_gap_ratio = 1.5\nturn_reads = 2.5\nbundle_reads = 1.7\nodd_bundle_reads = 0.3\n"
                                "long_bundle_reads = 0.2\nfree_bundle_notes = 6\nagain_share = 0.4\n"
                                "again_before_share = 0.8\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "The reading names are known.");
        CheckNear(file.reading.repeatCurve, 3.0, 1e-12, "repeat_curve");
        CheckNear(file.reading.repeatFreePoints, 1.0, 1e-12, "repeat_free_points");
        CheckNear(file.reading.repeatFullPoints, 12.0, 1e-12, "repeat_full_points");
        CheckNear(file.reading.repeatArrivalScale, 6.0, 1e-12, "repeat_arrival_scale");
        CheckNear(file.reading.repeatArrivalPower, 3.0, 1e-12, "repeat_arrival_power");
        CheckNear(file.reading.repeatBend, 1.5, 1e-12, "repeat_bend");
        CheckNear(file.reading.sameGapRatio, 1.5, 1e-12, "same_gap_ratio");
        CheckNear(file.reading.turnReads, 2.5, 1e-12, "turn_reads");
        CheckNear(file.reading.bundleReads, 1.7, 1e-12, "bundle_reads");
        CheckNear(file.reading.oddBundleReads, 0.3, 1e-12, "odd_bundle_reads");
        CheckNear(file.reading.longBundleReads, 0.2, 1e-12, "long_bundle_reads");
        CheckNear(file.reading.freeBundleNotes, 6.0, 1e-12, "free_bundle_notes");
        CheckNear(file.reading.againShare, 0.4, 1e-12, "again_share");
        CheckNear(file.reading.againBeforeShare, 0.8, 1e-12, "again_before_share");
        ReadingParameters noRead;
        noRead.turnReads = 0.0;
        Check(!AreUsable(noRead), "Notes that take turns must ask for a read.");

        std::istringstream unusable("repeat_full_points = 2\nspeed_power = 9\n");
        const auto reset = ReadParameters(unusable);
        Check(reset.problems.size() == 1 && AreUsable(reset.reading), "Unusable reading numbers fall back.");
        CheckNear(reset.reading.repeatFullPoints, 8.0, 1e-12, "The default end of the graph");
        CheckNear(reset.parameters.speedPower, 9.0, 1e-12, "The stamina numbers stay as read");
    }

    void EmptyAndSingleNotesAreRead()
    {
        const auto none = Read({});
        Check(none.notes.empty() && none.tree.passages.empty(), "No hits, no reading notes and no passages.");
        CheckNear(none.peakSpeed, 0.0, 1e-12, "No hits, no reading speed");
        const auto one = Read(Pattern("d", 1));
        CheckNear(one.notes[0].cost, 1.0, 1e-12, "A single note is one read");
        CheckNear(one.reads, 1.0, 1e-12, "The reads of a chart of one note");
        CheckNear(one.notes[0].speed, 0.0, 1e-12, "And no speed: nothing comes after it");
        // Two notes at the same time are still two hits a shortest gap apart: a don and a kat take turns.
        std::vector<ChartNote> together{{FromMs(0.0), taiko_key::Don, {}}, {FromMs(0.0), taiko_key::Kat, {}}};
        CheckNear(Read(together).reads, ReadingParameters{}.turnReads, 1e-12, "Notes at the same time are two hits");
    }

    // The reading speed of a group is its reads over its time as an 8th-note BPM, and every hit of the group has it.
    void ReadingSpeedIsTheReadsOverTheTimeOfTheGroup()
    {
        // k d d at 100 ms: 300 ms a group, so one read would be 100.
        const auto result = Read(Pattern("kdd", 3, 100.0));
        for (std::size_t hit = 0; hit < 3; ++hit)
        {
            CheckNear(result.notes[hit].speed, 160.0, 1e-9, "The first k d d: 1.6 reads in 300 ms");
            CheckNear(result.notes[hit + 3].speed, 90.0, 1e-9, "The second: 0.9 reads");
            CheckNear(result.notes[hit + 6].speed, 0.0, 1e-12, "The last group has no hit after it");
            CheckNear(result.notes[hit].reads, 1.6 / 3.0, 1e-12, "Every hit carries the same part of the reads");
        }
        Check(!result.notes[1].isReadingPoint && result.notes[3].isReadingPoint, "A group is read at its first hit.");
        CheckNear(result.notes[1].cost, 0.0, 1e-12, "The other hits ask for nothing themselves");
        CheckNear(result.peakSpeed, 160.0, 1e-9, "The highest reading speed");
        CheckNear(ReadShare(0, 4) + ReadShare(1, 4) + ReadShare(2, 4) + ReadShare(3, 4), 1.0, 1e-12,
                  "The parts of one read");
        // Twice as fast is twice the reading speed, with the same reads.
        const auto fast = Read(Pattern("kdd", 3, 50.0));
        CheckNear(fast.notes[0].speed, 320.0, 1e-9, "Half the gap, twice the speed");
        CheckNear(fast.reads, result.reads, 1e-12, "The reads do not depend on the speed");
        for (std::size_t index = 0; index < fast.notes.size(); ++index)
            CheckNear(fast.notes[index].cost, result.notes[index].cost, 1e-12, "Hit by hit");
    }

    void ReportHoldsTheReading()
    {
        const MeasuredChart measured({"Taiko", Pattern("kdd", 6)});
        const auto input = measured.Report("t", "v");
        const auto html = ReportHtml(input);
        Check(html.find("리딩 3회 · 노트 18개") != std::string::npos, "The reads are in the summary.");
        // k d d is read at its kat until it has come again four times: four bars.
        std::size_t bars = 0;
        for (auto at = html.find("class=\"read\""); at != std::string::npos; at = html.find("class=\"read\"", at + 1))
            ++bars;
        Check(bars == 4, "Every note that asks for a read has a bar.");
        Check(html.find("· 리딩 0.90회 · 묶어읽기 · 주기 1 반복 1회") != std::string::npos,
              "A note tells the kind of its group and the repeat it is part of.");
        Check(html.find("반복주기와 반복 횟수에 따라 남는 리딩") != std::string::npos, "The repeat graph is listed.");
        Check(html.find("묶어읽기 배율") != std::string::npos, "The numbers of the groups are listed.");
        const auto json = StyleDataJson(input);
        Check(json.find("\"point\":[1,0,0,1,0,0,") != std::string::npos, "The data holds the reading points.");
        Check(json.find("\"kind\":[2,0,0,2,") != std::string::npos, "And the kind of their groups.");
    }
} // namespace

TestList ReadingTests()
{
    return {
        {"APassageIsCutIntoTheFewestReads", APassageIsCutIntoTheFewestReads},
        {"AGroupAsksForReadsByItsKind", AGroupAsksForReadsByItsKind},
        {"TheReadsOfAGroupAreAdjustable", TheReadsOfAGroupAreAdjustable},
        {"ARunIsNeverCut", ARunIsNeverCut},
        {"EveryHitIsRead", EveryHitIsRead},
        {"TheNoteWhereTheRhythmChangesIsSharedByTwoPassages", TheNoteWhereTheRhythmChangesIsSharedByTwoPassages},
        {"OnlyNotesAtOneGapAreSeenTogether", OnlyNotesAtOneGapAreSeenTogether},
        {"PeriodGraphRunsFromTwoToEightReads", PeriodGraphRunsFromTwoToEightReads},
        {"AGroupThatComesAgainAsksForLess", AGroupThatComesAgainAsksForLess},
        {"RepeatGraphIsAdjustable", RepeatGraphIsAdjustable},
        {"EmptyAndSingleNotesAreRead", EmptyAndSingleNotesAreRead},
        {"ReadingSpeedIsTheReadsOverTheTimeOfTheGroup", ReadingSpeedIsTheReadsOverTheTimeOfTheGroup},
        {"ReportHoldsTheReading", ReportHoldsTheReading},
    };
}
