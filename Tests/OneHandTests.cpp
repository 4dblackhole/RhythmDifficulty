#include "OneHandDifficulty.h"
#include "OsuChartReader.h"
#include "ParameterFile.h"
#include "ReadingDifficulty.h"
#include "ReadingTests.h"
#include "GoalTests.h"
#include "HandLoadTests.h"
#include "StrokeTests.h"
#include "StyleTests.h"
#include "ReportWriter.h"
#include "TestSupport.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    double Peak(const std::vector<ChartNote> &notes, const OneHandParameters &parameters = {})
    {
        return MeasureOneHand({"Taiko", notes}, parameters).peakLevel;
    }

    // Rests take the whole load of a hit however old it is.
    OneHandParameters WithoutLongFatigue()
    {
        OneHandParameters parameters;
        parameters.longFatigueHits = 1e9;
        return parameters;
    }

    double JackPeak(std::size_t hits, double bpm)
    {
        std::vector<ChartNote> notes;
        Add(notes, hits, EighthGapMs(bpm), {taiko_key::Don});
        return Peak(notes);
    }

    // The hits-speed graph is what an even jack comes out at: every point of it is the level 250 player.
    void JackMatchesTheHitsSpeedGraph()
    {
        for (const auto &point : OneHandParameters{}.heldSpeed)
        {
            const auto hits = static_cast<std::size_t>(point.hits);
            CheckNear(JackPeak(hits, point.bpm), 250.0, 0.01, std::to_string(hits) + " hits");
            CheckNear(HeldSpeed(250.0, hits, {}), point.bpm, 1e-9, "HeldSpeed at " + std::to_string(hits) + " hits");
        }
        // Between two points the speed is read off the line between them.
        Check(HeldSpeed(250.0, 6, {}) < 330.0 && HeldSpeed(250.0, 6, {}) > 300.0, "6 hits lie between 5 and 9.");
        CheckNear(JackPeak(6, HeldSpeed(250.0, 6, {})), 250.0, 0.01, "A jack between two points");
    }

    // The graph is replaced by its points: another graph gives another jack, and only its shape counts.
    void HitsSpeedGraphIsReplaceable()
    {
        OneHandParameters steep;
        steep.heldSpeed = {{2.0, 500.0}, {5.0, 400.0}, {200.0, 250.0}};
        std::vector<ChartNote> five, steady;
        Add(five, 5, EighthGapMs(400.0), {taiko_key::Don});
        Add(steady, 400, EighthGapMs(250.0), {taiko_key::Don});
        CheckNear(Peak(five, steep), 250.0, 0.01, "400 BPM for 5 hits on the steep graph");
        CheckNear(Peak(steady, steep), 250.0, 0.01, "Past the last point the speed stays");
        OneHandParameters doubled = steep;
        for (auto &point : doubled.heldSpeed)
            point.bpm *= 2.0;
        CheckNear(Peak(five, doubled), 250.0, 0.01, "The same shape at twice the speeds is the same graph");

        OneHandParameters rising, tooFew, none;
        rising.heldSpeed = {{5.0, 300.0}, {9.0, 330.0}};
        tooFew.heldSpeed = {{1.0, 500.0}, {200.0, 250.0}};
        none.heldSpeed.clear();
        Check(!AreUsable(rising), "More hits may not be faster.");
        Check(!AreUsable(tooFew) && !AreUsable(none), "The graph starts at two hits and has a point.");
    }

    // Past 200 hits the speed a player holds keeps falling as far as the graph's last point and then stays.
    void LongJackWearsDownAndSettles()
    {
        CheckNear(HeldSpeed(250.0, 4000, {}), 243.0, 1e-9, "HeldSpeed past the last point");

        std::vector<ChartNote> jack;
        Add(jack, 3000, EighthGapMs(250.0), {taiko_key::Don});
        const auto result = MeasureOneHand({"Taiko", jack}, {});
        Check(result.notes[999].level > result.notes[199].level + 3.0, "1000 hits are harder than 200.");
        CheckNear(result.notes[2999].level, result.notes[1999].level, 0.01, "3000 hits are no harder than 2000");
        Check(result.notes[2999].level < 260.0, "And the level stays near the speed.");
    }

    // Every load is measured against its own gap, so the speed a player holds is proportional to the level and a
    // chart played twice as slow is half the level at every note.
    void LevelIsProportionalToSpeed()
    {
        for (const std::size_t hits : {2, 5, 30, 1000})
            CheckNear(HeldSpeed(60.0, hits, {}) / 60.0, HeldSpeed(400.0, hits, {}) / 400.0, 1e-6, "Held speed per level");
        CheckNear(JackPeak(200, 60.0), 60.0, 0.01, "60 BPM for 200 hits is level 60");
        CheckNear(JackPeak(200, 400.0), 400.0, 0.01, "400 BPM for 200 hits is level 400");

        std::vector<ChartNote> fast, slow;
        const std::vector<double> gaps{120.0, 120.0, 60.0, 60.0, 60.0, 240.0, 90.0, 90.0, 480.0, 60.0, 60.0, 120.0};
        double time = 0.0;
        for (std::size_t index = 0; index < gaps.size() * 20; ++index)
        {
            const int key = index % 5 < 3 ? taiko_key::Don : taiko_key::Kat;
            fast.push_back({FromMs(time), key, {}});
            slow.push_back({FromMs(time * 2.0), key, {}});
            time += gaps[index % gaps.size()];
        }
        const auto fastResult = MeasureOneHand({"Taiko", fast}, {}), slowResult = MeasureOneHand({"Taiko", slow}, {});
        constexpr double RoundingShare = 1e-9;
        for (std::size_t index = 0; index < fast.size(); ++index)
        {
            CheckNear(slowResult.notes[index].level * 2.0, fastResult.notes[index].level,
                      fastResult.notes[index].level * RoundingShare + 1e-9, "Half speed, half level");
            CheckNear(slowResult.notes[index].perColourLevel * 2.0, fastResult.notes[index].perColourLevel,
                      fastResult.notes[index].perColourLevel * RoundingShare + 1e-9, "Half speed, half level per colour");
        }
    }

    // A long stream, a rest that clears most of its load, then a burst: harder than the same burst fresh, and the
    // level right after the rest is low.
    void RestDoesNotClearLongFatigue()
    {
        const double eighth = EighthGapMs(250.0), fast = EighthGapMs(330.0);
        std::vector<ChartNote> fresh, tired;
        Add(fresh, 5, fast, {taiko_key::Don});
        Add(tired, 200, eighth, {taiko_key::Don});
        Add(tired, 5, fast, {taiko_key::Don}, 199.0 * eighth + 4.0 * eighth);
        const auto result = MeasureOneHand({"Taiko", tired}, {});
        Check(result.notes[200].level < result.notes[199].level * 0.85, "The rest lowers the level at once.");
        Check(result.notes[204].level > Peak(fresh) + 3.0, "The burst after the stream is harder than a fresh one.");
        Check(result.notes[204].level < Peak(fresh) * 1.07, "But only by what the rest left.");
        const auto noLongFatigue = WithoutLongFatigue();
        const auto without = MeasureOneHand({"Taiko", tired}, noLongFatigue);
        Check(without.notes[204].level < result.notes[204].level - 1.0, "The long fatigue is part of it.");

        // A long break clears the short load; the long fatigue only goes as the hits grow older.
        std::vector<ChartNote> later;
        Add(later, 200, eighth, {taiko_key::Don});
        Add(later, 5, fast, {taiko_key::Don}, 199.0 * eighth + 10000.0);
        Check(MeasureOneHand({"Taiko", later}, {}).notes[204].level > Peak(fresh) + 1.0, "Ten seconds later it is still there.");
        CheckNear(MeasureOneHand({"Taiko", later}, noLongFatigue).notes[204].level, Peak(fresh), 0.5,
                  "Without the long fatigue the break clears the hand");

        // After a stream the level of slow notes does not stay up.
        std::vector<ChartNote> slow;
        Add(slow, 200, 60.0, {taiko_key::Don});
        Add(slow, 5, 1000.0, {taiko_key::Don}, 199.0 * 60.0 + 1000.0);
        const auto after = MeasureOneHand({"Taiko", slow}, {});
        Check(after.notes[201].level < 40.0, "Two slow notes later the level is that of slow notes.");
    }

    // Two gaps in turn at the density of even 120 ms hits: the more uneven the rhythm, the harder, because the
    // short gap asks for more speed than the long gap gives back.
    void UnevenRhythmIsHarder()
    {
        const auto peakOf = [](double shortGap) {
            std::vector<ChartNote> notes;
            double time = 0.0;
            for (int hit = 0; hit < 400; ++hit)
            {
                notes.push_back({FromMs(time), taiko_key::Don, {}});
                time += hit % 2 == 0 ? shortGap : 240.0 - shortGap;
            }
            return Peak(notes);
        };
        // The recovery graph is steepest just below twice the gap, where the rise all but stops.
        constexpr double Slack = 1.5;
        double previous = peakOf(120.0);
        const double even = previous;
        for (const double shortGap : {115.0, 110.0, 105.0, 100.0, 96.0, 90.0, 85.0, 80.0, 72.0, 60.0})
        {
            const double level = peakOf(shortGap);
            Check(level >= previous - Slack, "A short gap of " + std::to_string(shortGap) + " ms is no easier than a longer one.");
            previous = level;
        }
        Check(peakOf(100.0) > even + 5.0, "100 and 140 ms are harder than 120 ms.");
        Check(peakOf(60.0) > even * 1.2, "A strong swing is much harder.");
    }

    void LongerJackIsHarderNoteByNote()
    {
        std::vector<ChartNote> notes;
        Add(notes, 200, EighthGapMs(250.0), {taiko_key::Kat});
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        Check(result.notes.size() == 200, "Every hit is measured.");
        Check(result.notes[0].level == 0.0, "A finger's first hit spends nothing.");
        Check(result.notes[20].level < result.notes[100].level, "Note 100 is harder than note 20.");
        Check(result.notes[100].level < result.notes[199].level, "The last note is the hardest.");
        Check(result.peakNote == 199, "The peak is the last note.");
        CheckNear(result.notes[199].usedAtPeak, 1.0, 0.02, "The peak player's tank is empty at the peak");
    }

    // 260 BPM 8ths for 200 hits and 200 BPM 16ths for 400 hits of a trill are the same player.
    void TrillIsOnePointThreeTimesSlowerPerFinger()
    {
        std::vector<ChartNote> trill;
        Add(trill, 400, EighthGapMs(200.0) / 2.0, {taiko_key::Don, taiko_key::Kat});
        const auto result = MeasureOneHand({"Taiko", trill}, {});
        CheckNear(result.peakLevel, 260.0, 3.0, "200 BPM 16th trill for 400 hits");
        Check(result.notes[0].finger == IndexFinger && result.notes[1].finger == MiddleFinger, "Don index, kat middle.");
        CheckNear(result.perColourPeakLevel, 200.0, 2.0, "Per colour: each hand plays 200 BPM 8ths for 200 hits");
        // The first kat only slides (400 / 3); from then on each finger returns after 150 ms: 200 * 1.3.
        CheckNear(result.notes[1].oneHandSpeed, 400.0 / 3.0, 1e-9, "One hand: the first change of colour is a slide");
        CheckNear(result.notes[2].oneHandSpeed, 260.0, 1e-9, "One hand: the finger's return carries the trill");
        CheckNear(result.notes[2].perColourSpeed, 200.0, 1e-9, "Per colour: 150 ms from the previous don");
    }

    // o o o o ooooo o o o o o o o ooo o: up slowly, up sharply in the burst, down slowly after it, up again.
    void LevelFollowsTheRhythmWithoutPilingUp()
    {
        const double eighth = EighthGapMs(250.0);
        std::vector<ChartNote> notes;
        Add(notes, 4, eighth, {taiko_key::Don});
        Add(notes, 5, eighth / 2.0, {taiko_key::Don}, 4.0 * eighth);
        Add(notes, 7, eighth, {taiko_key::Don}, 7.0 * eighth);
        Add(notes, 3, eighth / 2.0, {taiko_key::Don}, 14.0 * eighth);
        Add(notes, 1, eighth, {taiko_key::Don}, 16.0 * eighth);
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        const auto level = [&result](std::size_t index) { return result.notes[index].level; };
        Check(level(1) < level(2) && level(2) < level(3), "The first 8ths rise.");
        Check(level(5) > level(4) * 1.4 && level(8) > level(5), "The 16ths jump and keep rising.");
        Check(level(9) < level(8) && level(15) < level(9), "The 8ths after the burst fall.");
        // An 8th is twice the gap of the burst, so the burst's load goes within a few notes, not at once.
        Check(level(9) > level(8) * 0.9 && level(15) < level(8) * 0.85, "They fall over several notes.");
        Check(level(15) > level(3), "Seven 8ths later the hand is still above where the first 8ths left it.");
        Check(level(17) > level(16) && level(18) > level(17), "The triplet rises again.");
        // The speed looks at the gap to the previous note only: an 8th is 250 wherever it stands, a 16th 500.
        CheckNear(result.notes[2].oneHandSpeed, 250.0, 1e-9, "Speed of a 250 BPM 8th");
        CheckNear(result.notes[6].oneHandSpeed, 500.0, 1e-9, "Speed of a 16th");
        CheckNear(result.notes[10].oneHandSpeed, 250.0, 1e-9, "Speed of an 8th right after the burst");
        Check(result.notes[0].oneHandSpeed == 0.0, "The first note has no gap.");
        CheckNear(result.notes[6].perColourSpeed, 500.0, 1e-9, "One colour only: both values agree");
    }

    void FasterAfterSlowerAddsUp()
    {
        std::vector<ChartNote> slow, fast, both;
        Add(slow, 100, EighthGapMs(250.0), {taiko_key::Don});
        Add(fast, 9, EighthGapMs(300.0), {taiko_key::Don});
        Add(both, 100, EighthGapMs(250.0), {taiko_key::Don});
        Add(both, 9, EighthGapMs(300.0), {taiko_key::Don}, 99.0 * EighthGapMs(250.0) + EighthGapMs(300.0));
        Check(Peak(both) > Peak(slow) + 3.0 && Peak(both) > Peak(fast) + 3.0, "Both together are harder than either.");
    }

    void RestRefillsTheTank()
    {
        std::vector<ChartNote> once, shortRest, fiveGaps, longRest;
        Add(once, 9, 100.0, {taiko_key::Don});
        Add(shortRest, 9, 100.0, {taiko_key::Don});
        Add(shortRest, 9, 100.0, {taiko_key::Don}, 8.0 * 100.0 + 200.0);
        Add(fiveGaps, 9, 100.0, {taiko_key::Don});
        Add(fiveGaps, 9, 100.0, {taiko_key::Don}, 8.0 * 100.0 + 500.0);
        Add(longRest, 9, 100.0, {taiko_key::Don});
        Add(longRest, 9, 100.0, {taiko_key::Don}, 8.0 * 100.0 + 20000.0);
        const auto hitsOnly = WithoutLongFatigue();
        const double first = Peak(once, hitsOnly);
        CheckNear(Peak(longRest, hitsOnly), first, 0.5, "After a long rest the second burst is like the first");
        CheckNear(Peak(fiveGaps, hitsOnly), first, 1.5, "A rest of five gaps is nearly a long rest");
        Check(Peak(shortRest, hitsOnly) > first + 3.0, "A rest of two gaps leaves the second burst harder.");
        // Nine hits leave next to no long fatigue.
        CheckNear(Peak(longRest), first, 1.5, "With the long fatigue a short burst still clears");
    }

    // A 16th stream with one longer note in it. A quarter (4 times the gap) takes 90% of the load at once, an 8th
    // (2 times) half; the rest is what the stream's hits lose by being that many gaps older.
    void LongGapRecoversMost()
    {
        // Without the long fatigue the level is the load of the hits alone, so the shares can be read off it.
        const auto hitsOnly = WithoutLongFatigue();
        const auto loadKept = [&hitsOnly](double gapMs) {
            std::vector<ChartNote> notes;
            Add(notes, 200, 100.0, {taiko_key::Don});
            Add(notes, 1, 100.0, {taiko_key::Don}, 199.0 * 100.0 + gapMs);
            const auto result = MeasureOneHand({"Taiko", notes}, hitsOnly);
            CheckNear(result.notes[199].level, 300.0, 0.01, "200 hits of a 16th stream at 150 BPM");
            return std::pow(result.notes[200].level / result.notes[199].level, hitsOnly.speedPower);
        };
        // The load an even jack has after `gaps` gaps, as a share of the load after 199.
        const auto gained = [&hitsOnly](std::size_t gaps) {
            return std::pow(HeldRatio(static_cast<double>(gaps + 1), hitsOnly), -hitsOnly.speedPower);
        };
        // The 199 hits of the stream are 4 (2, 1) gaps older at the next note, which itself adds next to nothing.
        CheckNear(loadKept(400.0), 0.1 * (gained(203) - gained(4)), 0.002, "Load kept across a quarter");
        CheckNear(loadKept(200.0), 0.5 * (gained(201) - gained(2)), 0.002, "Load kept across an 8th");
        CheckNear(loadKept(100.0), gained(200), 0.002, "The stream's own gap takes nothing");

        std::vector<ChartNote> notes;
        Add(notes, 200, 100.0, {taiko_key::Don});
        Add(notes, 200, 100.0, {taiko_key::Don}, 199.0 * 100.0 + 400.0);
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        Check(result.notes[200].level < result.notes[199].level * 0.82, "Right after the quarter the hand is fresher.");
        Check(result.notes[210].level > result.notes[200].level + 20.0, "The stream loads it again.");
        Check(result.notes[399].level > result.notes[199].level, "And the second half ends harder than the first.");
        CheckNear(result.notes[399].level, result.notes[199].level, 8.0, "By what the quarter left only");
    }

    // The recovery graph is read between its points and past its last point.
    void RecoveryGraphIsReadBetweenPoints()
    {
        const OneHandParameters parameters;
        CheckNear(RecoveredShare(0.5, parameters), 0.0, 1e-12, "A shorter gap takes nothing");
        CheckNear(RecoveredShare(1.0, parameters), 0.0, 1e-12, "The load's own gap takes nothing");
        CheckNear(RecoveredShare(1.25, parameters), 0.01, 1e-12, "1.25 times");
        CheckNear(RecoveredShare(2.0, parameters), 0.5, 1e-12, "2 times");
        CheckNear(RecoveredShare(4.0, parameters), 0.9, 1e-12, "4 times");
        // Halfway between 2 and 3 the share left is the geometric mean of 0.5 and 0.23.
        CheckNear(RecoveredShare(2.5, parameters), 1.0 - std::sqrt(0.5 * 0.23), 1e-12, "2.5 times");
        // Past 5 it goes on as from 4 to 5: the share left falls from 0.1 to 0.04, then to 0.016.
        CheckNear(RecoveredShare(6.0, parameters), 1.0 - 0.016, 1e-12, "6 times");
        Check(RecoveredShare(50.0, parameters) <= 1.0, "It never takes more than all.");

        OneHandParameters none, backwards, all;
        none.recovery.clear();
        backwards.recovery = {{2.0, 0.5}, {1.5, 0.6}};
        all.recovery = {{2.0, 1.0}};
        CheckNear(RecoveredShare(10.0, none), 0.0, 1e-12, "No points: rests take nothing at once");
        Check(AreUsable(none) && !AreUsable(backwards), "Points must be in rising order.");
        Check(!AreUsable(all), "A point may not take everything.");
    }

    // ddd_ddd_: mashing the triples all the way to even hits lowers the level. A narrow window does not: its hits
    // are slower but its rests are shorter, and the rests are worth about as much.
    void MashingEvensOutTriples()
    {
        std::vector<ChartNote> notes;
        for (int group = 0; group < 20; ++group)
            Add(notes, 3, 100.0, {taiko_key::Don}, 400.0 * group);
        OneHandParameters narrow, wide;
        narrow.mashWindowMs = 10.0;
        wide.mashWindowMs = 34.0;
        const double strict = Peak(notes), some = Peak(notes, narrow), even = Peak(notes, wide);
        Check(strict > even + 5.0, "Fully mashed triples are easier than the chart's own rhythm.");
        CheckNear(some, strict, 3.0, "A little mashing gives up about as much rest as it saves speed");
        const auto result = MeasureOneHand({"Taiko", notes}, wide);
        CheckNear(result.notes[30].oneHandSpeed, 30000.0 / (400.0 / 3.0), 2.0, "Fully mashed triples are even");
    }

    void OnlyHitsAreMeasured()
    {
        std::vector<ChartNote> notes{{FromMs(0), taiko_key::Roll, FromMs(900)},
                                     {FromMs(1000), taiko_key::BigDon, {}},
                                     {FromMs(1100), taiko_key::Balloon, FromMs(1900)},
                                     {FromMs(2000), taiko_key::BigKat, {}}};
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        Check(result.notes.size() == 2, "Rolls and balloons are left out.");
        Check(result.notes[0].chartIndex == 1 && result.notes[1].finger == MiddleFinger, "Big notes are one hit.");
        Check(!MeasureOneHand({"Taiko", {}}, {}).peakNote, "An empty chart has no peak.");
        Check(result.peakLevel > 0.0 && result.peakLevel < 30.0, "Two notes a second apart stay below their speed.");
    }

    // The chart of `text`, which must be one.
    OsuChart ChartFrom(std::istream &text)
    {
        auto read = ReadOsuChart(text);
        Check(read.chart.has_value(), "The chart is read: " + read.problem);
        return std::move(*read.chart);
    }

    void ABadChartIsAProblemAndNoChart()
    {
        const std::string head = "[General]\nMode: 1\n", timing = "[TimingPoints]\n0,300,4,1,0,100,1,0\n";
        struct Row
        {
            std::string text;
            std::string_view problem;
        };
        const std::vector<Row> rows{
            {"[General]\nMode: 3\n", "Only native osu!taiko charts"},
            {"[HitObjects]\n256,192,1000,1,0\n", "Only native osu!taiko charts"},
            {head + timing + "[HitObjects]\n256,192,x,1,0\n", "Line 6: 'x' is not a number."},
            {head + timing + "[HitObjects]\n256,192,1000\n", "Line 6: incomplete hit object."},
            {head + timing + "[HitObjects]\n256,192,1000,2,0,L|1:1\n", "Line 6: incomplete slider."},
            {head + "[HitObjects]\n256,192,1000,2,0,L|1:1,1,140\n", "no uninherited timing point"},
            {head + timing + "[HitObjects]\n256,192,1000,12,0\n", "Line 6: incomplete spinner."},
            {head + timing + "[HitObjects]\n256,192,1000,16,0\n", "Line 6: unknown hit object type."},
            {head + "[TimingPoints]\n0\n", "Line 4: incomplete timing point."},
            {head + "[Difficulty]\nSliderMultiplier:0\n" + timing, "SliderMultiplier must be above 0."},
            {head + timing + "[HitObjects]\n256,192,1000,1,0\n256,192,y,1,0\n256,192,z,1,0\n", "Line 7: 'y' is not a number."},
        };
        for (const auto &row : rows)
        {
            std::istringstream text(row.text);
            const auto read = ReadOsuChart(text);
            Check(!read.chart.has_value(), "No chart comes from: " + row.text);
            Check(read.problem.find(row.problem) != std::string::npos,
                  "The problem says why: expected '" + std::string(row.problem) + "', got '" + read.problem + "'");
        }
        const auto missing = ReadOsuChart(std::filesystem::path("no such chart.osu"));
        Check(!missing.chart.has_value() && !missing.problem.empty(), "A file that cannot be opened is a problem.");

        std::istringstream good(head + timing + "[HitObjects]\n256,192,1000,1,0\n256,192,1500,2,0,L|1:1,1,140\n"
                                                "256,192,3000,12,0,4000\n");
        const auto read = ReadOsuChart(good);
        Check(read.chart.has_value() && read.problem.empty(), "A good chart has no problem.");
        Check(read.chart->input.notes.size() == 3, "And its hit, roll and balloon.");
        Check(read.chart->input.notes[1].end.has_value() && read.chart->input.notes[2].end == FromMs(4000.0),
              "The roll and the balloon have their ends.");
    }

    // Lines of `name = text`, as a parameter file has them.
    std::string AsFile(const std::vector<NamedValue> &values)
    {
        std::string lines;
        for (const auto &value : values)
            lines += std::string(value.name) + " = " + value.text + "\n";
        return lines;
    }

    void ListedParametersReadBackTheSame()
    {
        const auto defaults = NamedValues(ParameterFile{});
        for (std::size_t index = 0; index < defaults.size(); ++index)
        {
            for (std::size_t other = index + 1; other < defaults.size(); ++other)
                Check(defaults[index].name != defaults[other].name, "Every name is listed once.");
        }
        std::istringstream changed("speed_power = 9\nmash_judgement = ok\nrecovery = 2:0.4 4:0.8\nturn_reads = 1.25\n"
                                   "physical_base = 140\ngoal_steepness = 18\nbeat_times = 2.5\n"
                                   "slide_factor = 0.3333333333333333\n");
        const auto changedFile = ReadParameters(changed);
        Check(changedFile.problems.empty(), "The changed numbers are read.");
        for (const auto &file : {ParameterFile{}, changedFile})
        {
            const auto listed = NamedValues(file);
            std::istringstream text(AsFile(listed));
            const auto back = ReadParameters(text);
            Check(back.problems.empty(), "Every listed line is a line the file takes.");
            Check(AsFile(NamedValues(back)) == AsFile(listed), "And reads back as the same values.");
        }
        const auto listed = AsFile(NamedValues(changedFile));
        for (const std::string_view line : {"speed_power = 9\n", "mash_judgement = ok\n", "recovery = 2:0.4 4:0.8\n",
                                            "turn_reads = 1.25\n", "physical_base = 140\n", "goal_steepness = 18\n",
                                            "beat_times = 2.5\n", "long_fatigue_hits = 100\n", "gauge_pass = 60\n"})
            Check(listed.find(line) != std::string::npos, "The list holds " + std::string(line));
        Check(AsFile(defaults).find("mash_judgement = none\n") != std::string::npos,
              "Without a mash judgement the list says none.");
    }

    void ParameterFileReadsNamesAndReportsProblems()
    {
        std::istringstream text("# comment\nspeed_power = 9\nlong_fatigue_hits=20 # tail\ntrill_factor = x\nnope = 1\n");
        const auto file = ReadParameters(text);
        CheckNear(file.parameters.speedPower, 9.0, 1e-12, "speed_power");
        CheckNear(file.parameters.longFatigueHits, 20.0, 1e-12, "long_fatigue_hits");
        CheckNear(file.parameters.trillFactor, 1.3, 1e-12, "A bad value keeps the default");
        Check(file.problems.size() == 2, "Two lines are reported.");

        std::istringstream unusable("speed_power = 0\n");
        const auto reset = ReadParameters(unusable);
        Check(reset.problems.size() == 1 && AreUsable(reset.parameters), "Unusable numbers fall back to defaults.");

        std::istringstream graph("recovery = 2:0.4  4:0.8\nheld_speed = 2:400 200:250\n");
        const auto points = ReadParameters(graph);
        Check(points.problems.empty() && points.parameters.recovery.size() == 2, "The recovery points are read.");
        CheckNear(points.parameters.recovery[1].multiple, 4.0, 1e-12, "The second point's multiple");
        CheckNear(points.parameters.recovery[1].share, 0.8, 1e-12, "The second point's share");
        Check(points.parameters.heldSpeed.size() == 2, "The hits-speed points are read.");
        CheckNear(points.parameters.heldSpeed[0].bpm, 400.0, 1e-12, "The first point's speed");
        std::istringstream broken("recovery = 2:0.4 4\n");
        const auto kept = ReadParameters(broken);
        Check(kept.problems.size() == 1, "A point without a share is reported.");
        Check(kept.parameters.recovery.size() == OneHandParameters{}.recovery.size(), "And the default graph stays.");
    }

    // osu!taiko: GREAT 50 - 3 OD; OK 120 - 8 OD up to OD 5 and 110 - 6 OD from there.
    void JudgementWindowsFollowTheOverallDifficulty()
    {
        const struct
        {
            double difficulty, greatMs, okMs;
        } expected[]{{0.0, 50.0, 120.0}, {3.0, 41.0, 96.0}, {5.0, 35.0, 80.0}, {6.5, 30.5, 71.0},
                     {7.0, 29.0, 68.0},  {10.0, 20.0, 50.0}, {12.0, 20.0, 50.0}, {-1.0, 50.0, 120.0}};
        for (const auto &row : expected)
        {
            const auto windows = OsuTaikoWindows(row.difficulty);
            CheckNear(windows.greatMs, row.greatMs, 1e-9, "GREAT at OD " + std::to_string(row.difficulty));
            CheckNear(windows.okMs, row.okMs, 1e-9, "OK at OD " + std::to_string(row.difficulty));
        }

        const std::string head = "[General]\nMode: 1\n[Difficulty]\n", tail = "[TimingPoints]\n0,300,4,1,0,100,1,0\n"
                                                                             "[HitObjects]\n256,192,1000,1,0\n";
        std::istringstream named(head + "OverallDifficulty:6.5\n" + tail), unnamed(head + tail);
        const auto chart = ChartFrom(named), plain = ChartFrom(unnamed);
        CheckNear(chart.overallDifficulty, 6.5, 1e-12, "The chart's OverallDifficulty");
        CheckNear(chart.windows.greatMs, 30.5, 1e-9, "The chart's GREAT window");
        CheckNear(chart.windows.okMs, 71.0, 1e-9, "The chart's OK window");
        CheckNear(plain.overallDifficulty, 5.0, 1e-12, "A chart without the line has osu!'s default");
        CheckNear(plain.windows.greatMs, 35.0, 1e-9, "And that default's GREAT window");
    }

    // `mash_judgement` names the judgement whose window is the mash window; without it `mash_window_ms` stays.
    void MashWindowComesFromTheNamedJudgement()
    {
        const auto windows = OsuTaikoWindows(6.0);
        const auto mashOf = [&windows](const std::string &lines) {
            std::istringstream text(lines);
            const auto file = ReadParameters(text);
            Check(file.problems.empty(), "'" + lines + "' is read without a problem.");
            return ParametersFor(file, windows).mashWindowMs;
        };
        CheckNear(mashOf("mash_window_ms = 10\n"), 10.0, 1e-12, "No judgement: the number of the file");
        CheckNear(mashOf("mash_window_ms = 10\nmash_judgement = great\n"), 32.0, 1e-9, "GREAT at OD 6");
        CheckNear(mashOf("mash_judgement = ok # tail\n"), 74.0, 1e-9, "OK at OD 6");
        CheckNear(mashOf("mash_judgement = great\nmash_judgement = none\nmash_window_ms = 4\n"), 4.0, 1e-12,
                  "`none` goes back to the number");

        std::istringstream unknown("mash_judgement = perfect\n");
        const auto file = ReadParameters(unknown);
        Check(file.problems.size() == 1 && !file.mashJudgement, "An unknown judgement is reported and none is used.");

        // The triples of MashingEvensOutTriples: the wide windows of a low OD mash them even, those of OD 10 do not.
        std::vector<ChartNote> notes;
        for (int group = 0; group < 20; ++group)
            Add(notes, 3, 100.0, {taiko_key::Don}, 400.0 * group);
        std::istringstream great("mash_judgement = great\n");
        const auto byGreat = ReadParameters(great);
        const double easy = Peak(notes, ParametersFor(byGreat, OsuTaikoWindows(0.0)));
        const double strict = Peak(notes, ParametersFor(byGreat, OsuTaikoWindows(10.0)));
        Check(strict > easy + 5.0, "A stricter judgement leaves less to mash, so the chart is harder.");
        const double between = Peak(notes, ParametersFor(byGreat, OsuTaikoWindows(5.0)));
        Check(between < strict && between > easy - 1e-9, "The OD between them lies between them.");
    }

    // dddd k dddd at 120 ms: the kat is a roll onto the middle finger, which has played nothing before. The
    // share of a jack it takes goes from the exact share to the slide factor as the mash window covers its gap.
    void StricterJudgementLeavesLessOfTheSlide()
    {
        std::vector<ChartNote> notes;
        Add(notes, 4, 120.0, {taiko_key::Don});
        Add(notes, 1, 120.0, {taiko_key::Kat}, 480.0);
        Add(notes, 4, 120.0, {taiko_key::Don}, 600.0);
        const auto shareAt = [&notes](double exact, double window) {
            OneHandParameters parameters;
            parameters.exactSlideFactor = exact;
            parameters.mashWindowMs = window;
            const auto result = MeasureOneHand({"Taiko", notes}, parameters);
            return result.notes[4].oneHandSpeed / result.notes[3].oneHandSpeed;
        };
        const double slide = OneHandParameters{}.slideFactor;
        CheckNear(shareAt(0.65, 0.0), 0.65, 1e-9, "No room to mash: the exact share");
        // The mashed hits settle to within a hundredth of a millisecond of even, so the two gaps differ a little.
        const double settled = 1e-3;
        CheckNear(shareAt(0.65, 30.0), (0.65 + slide) / 2.0, settled, "Half the gap covered: midway");
        CheckNear(shareAt(0.65, 60.0), slide, settled, "The whole gap covered: the slide factor");
        CheckNear(shareAt(0.65, 90.0), slide, settled, "A wider window takes nothing more off");
        CheckNear(shareAt(slide, 0.0), slide, 1e-9, "Equal shares: the window makes no difference");
        CheckNear(shareAt(slide, 30.0), slide, settled, "Equal shares: the window makes no difference");
        OneHandParameters negative;
        negative.exactSlideFactor = -0.1;
        Check(!AreUsable(negative), "A share below 0 cannot be used.");
    }

    // d d k k d at 120 ms. One hand: the kat that comes once is a slide, and the trill load lands on the don that
    // comes back (360 ms after the last don: 83.3 * 1.3). Per colour each hand sees its own gaps.
    void ColourChangeIsSeenTwoWays()
    {
        std::vector<ChartNote> notes;
        Add(notes, 5, 120.0, {taiko_key::Don, taiko_key::Don, taiko_key::Kat, taiko_key::Kat, taiko_key::Don});
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        const std::vector<double> oneHand{0.0, 250.0, 250.0 / 3.0, 250.0, 30000.0 / 360.0 * 1.3};
        const std::vector<double> perColour{0.0, 250.0, 0.0, 250.0, 30000.0 / 360.0};
        for (std::size_t index = 0; index < notes.size(); ++index)
        {
            CheckNear(result.notes[index].oneHandSpeed, oneHand[index], 1e-9, "One hand #" + std::to_string(index));
            CheckNear(result.notes[index].perColourSpeed, perColour[index], 1e-9,
                      "Per colour #" + std::to_string(index));
        }
    }

    // ooo______o: in the report the line falls at the last note of the burst, not at the far note.
    // d d d k d d at 120 ms: the single kat is light, the returning don carries the trill (240 ms: 125 * 1.3).
    void SingleColourChangeLoadsTheReturn()
    {
        std::vector<ChartNote> notes;
        Add(notes, 6, 120.0,
            {taiko_key::Don, taiko_key::Don, taiko_key::Don, taiko_key::Kat, taiko_key::Don, taiko_key::Don});
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        CheckNear(result.notes[3].oneHandSpeed, 250.0 / 3.0, 1e-9, "The kat that comes once");
        CheckNear(result.notes[4].oneHandSpeed, 162.5, 1e-9, "The don that comes back");
        CheckNear(result.notes[5].oneHandSpeed, 250.0, 1e-9, "Back to the jack");
        OneHandParameters noSlide;
        noSlide.slideFactor = 0.0;
        noSlide.exactSlideFactor = 0.0;
        CheckNear(MeasureOneHand({"Taiko", notes}, noSlide).notes[3].oneHandSpeed, 0.0, 1e-9, "The slide is a number");
    }

    // Both hands in turn: 400 even hits at BPM 500 are 200 hits at BPM 250 for each hand.
    void AlternatingHalvesAnEvenStream()
    {
        std::vector<ChartNote> notes;
        Add(notes, 400, EighthGapMs(500.0), {taiko_key::Don});
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        CheckNear(result.alternatingPeakLevel, 250.0, 0.01, "Each hand plays a 200-hit jack at half the speed");
        Check(result.peakLevel > 490.0, "One hand plays all 400 at the full speed.");
        Check(result.notes[0].alternatingHand == MainHand, "The main hand takes the first note.");
        Check(result.notes[1].alternatingHand == OffHand, "The off hand takes the second.");
        CheckNear(result.notes[1].alternatingSpeed, 0.0, 1e-9, "A hand's first note has no gap");
        CheckNear(result.notes[2].alternatingSpeed, 250.0, 1e-9, "The main hand's second note");
    }

    // d d k k at 60 ms: each hand gets d k d k at 120 ms and trills with its two fingers (a finger comes back
    // after 240 ms: 125 * 1.3). d k d k gives each hand one colour: a jack at 120 ms.
    void AlternatingHandsUseBothFingers()
    {
        std::vector<ChartNote> pairs, single;
        Add(pairs, 12, 60.0, {taiko_key::Don, taiko_key::Don, taiko_key::Kat, taiko_key::Kat});
        Add(single, 12, 60.0, {taiko_key::Don, taiko_key::Kat});
        CheckNear(MeasureOneHand({"Taiko", pairs}, {}).notes[8].alternatingSpeed, 162.5, 1e-9, "A trill in each hand");
        CheckNear(MeasureOneHand({"Taiko", single}, {}).notes[8].alternatingSpeed, 250.0, 1e-9, "A jack in each hand");
        CheckNear(MeasureOneHand({"Taiko", single}, {}).notes[9].alternatingSpeed, 250.0, 1e-9,
                  "The off hand counts as fast as the main hand in this graph");
    }

    // o o ooo at 100 / 50 ms, the same colour: playing every note in turn is far easier than one hand.
    void AlternatingEasesMixedRhythm()
    {
        std::vector<ChartNote> notes;
        double time = 0.0;
        for (int repeat = 0; repeat < 12; ++repeat)
        {
            for (const double gap : {100.0, 100.0, 50.0, 50.0, 100.0})
            {
                notes.push_back({FromMs(time), taiko_key::Don, {}});
                time += gap;
            }
        }
        const auto result = MeasureOneHand({"Taiko", notes}, {});
        Check(result.alternatingPeakLevel < result.peakLevel * 0.5, "Less than half of one hand.");
        Check(result.alternatingPeakLevel > 150.0, "But not free: each hand still plays 150 ms and 100 ms gaps.");
    }

    // The stream factor scales the alternating graph. The off-hand factor is read but leaves both graphs alone.
    void StreamFactorScalesAndOffHandFactorWaits()
    {
        std::vector<ChartNote> notes;
        Add(notes, 400, EighthGapMs(500.0), {taiko_key::Don});
        OneHandParameters stream;
        stream.streamFactor = 1.1;
        CheckNear(MeasureOneHand({"Taiko", notes}, stream).alternatingPeakLevel, 275.0, 0.02, "The stream factor");
        OneHandParameters offHand;
        offHand.offHandFactor = 0.8;
        const auto result = MeasureOneHand({"Taiko", notes}, offHand);
        CheckNear(result.notes[398].alternatingLevel, 250.0, 0.01, "The main hand is as it was");
        CheckNear(result.notes[399].alternatingLevel, 250.0, 0.01, "And so is the off hand");
        CheckNear(result.peakLevel, MeasureOneHand({"Taiko", notes}, {}).peakLevel, 1e-9, "One hand is untouched");
        std::istringstream text("stream_factor = 1.1\noff_hand_factor = 0.8\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "Both names are known.");
        CheckNear(file.parameters.streamFactor, 1.1, 1e-12, "stream_factor");
        CheckNear(file.parameters.offHandFactor, 0.8, 1e-12, "off_hand_factor");
        std::istringstream zero("off_hand_factor = 0\n");
        Check(ReadParameters(zero).problems.size() == 1, "A factor of 0 cannot be used.");
    }

    void GraphFallsRightAfterABurst()
    {
        std::vector<ChartNote> notes;
        Add(notes, 3, 60.0, {taiko_key::Don}, 1000.0);
        Add(notes, 1, 60.0, {taiko_key::Don}, 1000.0 + 60.0 * 9.0);
        const OneHandParameters parameters;
        const ChartInput chart{"Taiko", notes};
        const auto result = MeasureOneHand(chart, parameters);
        CheckNear(result.notes[3].oneHandSpeed, 30000.0 / 420.0, 1e-9, "The far note is slow");
        const auto html = ReportHtml(MeasuredChart(chart).Report("t", "v"));
        // The whole-chart graph spans 1 s to 3 s over 930 units from x = 60: the burst ends at 1.12 s = 115.8 and
        // the far note is at 1.54 s = 311.1. Speed 500 is the top (y 20), 71.4 is y 191.4.
        Check(html.find("115.8,20.0 115.8,191.4 311.1,191.4") != std::string::npos,
              "The line drops at the end of the burst and stays low across the gap.");
    }

    void ReportHoldsTheGraphs()
    {
        std::istringstream osu("osu file format v14\n[General]\nMode: 1\n[Metadata]\nTitle:T<est\nVersion:Oni\n"
                               "[Difficulty]\nSliderMultiplier:1.4\n[TimingPoints]\n0,300,4,1,0,100,1,0\n"
                               "[HitObjects]\n256,192,1000,1,0\n256,192,1100,1,8\n256,192,1200,1,4\n");
        const auto chart = ChartFrom(osu);
        const MeasuredChart measured(chart.input);
        const auto &result = measured.result;
        const auto html = ReportHtml(measured.Report(chart.title, chart.version));
        Check(result.notes.size() == 3, "Three hits are read.");
        Check(html.find("id=\"overview\"") != std::string::npos, "The whole-chart graph is there.");
        Check(html.find("id=\"closeup\"") != std::string::npos, "The close-up is there.");
        Check(html.find("T&lt;est") != std::string::npos, "The title is escaped.");
        Check(html.find("완전양타 최고") != std::string::npos, "The alternating peak is in the summary.");
        Check(html.find("완전양타 R ") != std::string::npos, "A note tells which hand takes it.");
    }
} // namespace

int main()
{
    TestList tests{
        {"JackMatchesTheHitsSpeedGraph", JackMatchesTheHitsSpeedGraph},
        {"HitsSpeedGraphIsReplaceable", HitsSpeedGraphIsReplaceable},
        {"LongJackWearsDownAndSettles", LongJackWearsDownAndSettles},
        {"LevelIsProportionalToSpeed", LevelIsProportionalToSpeed},
        {"RestDoesNotClearLongFatigue", RestDoesNotClearLongFatigue},
        {"UnevenRhythmIsHarder", UnevenRhythmIsHarder},
        {"RecoveryGraphIsReadBetweenPoints", RecoveryGraphIsReadBetweenPoints},
        {"LongerJackIsHarderNoteByNote", LongerJackIsHarderNoteByNote},
        {"TrillIsOnePointThreeTimesSlowerPerFinger", TrillIsOnePointThreeTimesSlowerPerFinger},
        {"LevelFollowsTheRhythmWithoutPilingUp", LevelFollowsTheRhythmWithoutPilingUp},
        {"FasterAfterSlowerAddsUp", FasterAfterSlowerAddsUp},
        {"RestRefillsTheTank", RestRefillsTheTank},
        {"LongGapRecoversMost", LongGapRecoversMost},
        {"MashingEvensOutTriples", MashingEvensOutTriples},
        {"OnlyHitsAreMeasured", OnlyHitsAreMeasured},
        {"ParameterFileReadsNamesAndReportsProblems", ParameterFileReadsNamesAndReportsProblems},
        {"ABadChartIsAProblemAndNoChart", ABadChartIsAProblemAndNoChart},
        {"ListedParametersReadBackTheSame", ListedParametersReadBackTheSame},
        {"JudgementWindowsFollowTheOverallDifficulty", JudgementWindowsFollowTheOverallDifficulty},
        {"MashWindowComesFromTheNamedJudgement", MashWindowComesFromTheNamedJudgement},
        {"StricterJudgementLeavesLessOfTheSlide", StricterJudgementLeavesLessOfTheSlide},
        {"ColourChangeIsSeenTwoWays", ColourChangeIsSeenTwoWays},
        {"SingleColourChangeLoadsTheReturn", SingleColourChangeLoadsTheReturn},
        {"AlternatingHalvesAnEvenStream", AlternatingHalvesAnEvenStream},
        {"AlternatingHandsUseBothFingers", AlternatingHandsUseBothFingers},
        {"AlternatingEasesMixedRhythm", AlternatingEasesMixedRhythm},
        {"StreamFactorScalesAndOffHandFactorWaits", StreamFactorScalesAndOffHandFactorWaits},
        {"GraphFallsRightAfterABurst", GraphFallsRightAfterABurst},
        {"ReportHoldsTheGraphs", ReportHoldsTheGraphs},
    };
    for (auto &test : ReadingTests())
        tests.push_back(std::move(test));
    for (auto &test : StyleTests())
        tests.push_back(std::move(test));
    for (auto &test : StrokeTests())
        tests.push_back(std::move(test));
    for (auto &test : HandLoadTests())
        tests.push_back(std::move(test));
    for (auto &test : GoalTests())
        tests.push_back(std::move(test));
    int failures = 0;
    for (const auto &[name, test] : tests)
    {
        try
        {
            test();
            std::printf("PASS %s\n", name);
        }
        catch (const std::exception &error)
        {
            ++failures;
            std::printf("FAIL %s: %s\n", name, error.what());
        }
    }
    return failures == 0 ? 0 : 1;
}
