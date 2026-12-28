#include "StyleTests.h"
#include "ChartMeasure.h"
#include "NoteTiming.h"
#include "ParameterFile.h"
#include "PlayStyle.h"
#include "MonoBuzz.h"
#include "ReportWriter.h"
#include "StyleDifficulty.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    // 16th notes at BPM 250 (60 ms) with 8th-note gaps between the runs, a run of 24th notes (40 ms) and a 4th-note
    // rest: every way of playing takes it differently.
    constexpr std::string_view MixedColours = "dddkkdkkddkddkdkkdddkkdkdd";
    const std::vector<double> MixedGapsMs{120.0, 60.0, 60.0,  120.0, 60.0, 60.0, 60.0, 120.0, 40.0,
                                          40.0,  40.0, 40.0,  120.0, 60.0, 60.0, 60.0, 60.0,  240.0,
                                          60.0,  60.0, 120.0, 120.0, 60.0, 60.0, 60.0};

    ChartInput MixedChart()
    {
        return {"Taiko", Gapped(MixedColours, MixedGapsMs)};
    }

    const StyleResult &StyleOf(const MeasuredChart &measured, std::string_view name)
    {
        for (const auto &style : measured.styles)
        {
            if (style.name == name)
                return style;
        }
        throw std::runtime_error("No way of playing has the name " + std::string(name));
    }

    bool IsRange(const HitRange &range, std::size_t first, std::size_t count)
    {
        return range.first == first && range.count == count;
    }

    // The 16th notes are the gap that comes often, so the beat gap is the 8th note: 120 ms. Notes closer than
    // that are fast notes; the 24th notes are fast notes too.
    void TheBeatGapIsReadFromTheGapsThatComeOften()
    {
        const MeasuredChart measured(MixedChart());
        const auto &tempo = measured.tempo;
        for (const double beatMs : tempo.beatGapsMs)
            CheckNear(beatMs, 120.0, 1e-9, "Twice the 16th-note gap");
        Check(tempo.fastRuns.size() == 6, "Six stretches of fast notes.");
        Check(IsRange(tempo.fastRuns[0], 1, 3) && IsRange(tempo.fastRuns[1], 4, 4), "The first two runs of 16th notes.");
        Check(IsRange(tempo.fastRuns[2], 8, 5), "The 24th notes.");
        Check(IsRange(tempo.fastRuns[4], 18, 3) && IsRange(tempo.fastRuns[5], 22, 4), "The runs after the rest.");
        Check(tempo.beatRuns.size() == 2, "The 4th-note rest cuts the notes up to the beat gap in two.");
        Check(IsRange(tempo.beatRuns[0], 0, 18) && IsRange(tempo.beatRuns[1], 18, 8), "Before and after the rest.");

        // Slow notes only: the beat gap stops at the 8th note of BPM 180, so nothing is fast.
        const MeasuredChart slow({"Taiko", Pattern("dk", 6, 300.0)});
        CheckNear(slow.tempo.beatGapsMs[0], 30000.0 / 180.0, 1e-9, "The longest beat gap");
        Check(slow.tempo.fastRuns.empty() && slow.tempo.beatRuns.empty(), "No fast notes, nothing in turn.");

        StyleParameters wide;
        wide.tempo.slowestBeatBpm = 90.0;
        const MeasuredChart slower({"Taiko", Pattern("dk", 6, 300.0)}, wide);
        CheckNear(slower.tempo.beatGapsMs[0], 30000.0 / 90.0, 1e-9, "The limit is a number of the file");
        Check(slower.tempo.fastRuns.empty(), "Notes at the gap that comes often are not fast notes.");
        Check(slower.tempo.beatRuns.size() == 1 && IsRange(slower.tempo.beatRuns[0], 0, 12),
              "With the longer beat gap they are played in turn.");
    }

    // A way of playing and the hands (R main, L off), fingers (i index, m middle) and start hands it gives the
    // mixed chart.
    struct Hands
    {
        std::string_view name;
        std::string_view hands;
        std::string_view fingers;
        std::string_view startHands;
    };

    constexpr std::array ExpectedHands{
        Hands{"원핸드", "RRRRRRRRRRRRRRRRRRRRRRRRRR", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업원핸드", "RRRLLRLLRRLRRLRLLRRRLLRLRR", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"롤링1", "RRLRRRRLRLRRLRRRLRRLRRRRRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업롤링1", "RRLLLRLRRLLRLLRLRRRLLLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"kkdd1", "RRRLLRLLRRLRRLRLLRRRLLRLRR", "iimiiiimimiimiiimiimiiiiim", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"롤링2", "RRLRRRRLRLRRLRRRLRRLRRRRRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업롤링2", "RRLLLRLRRLLRLLRLRRRLLLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"kkdd2", "RRRLLRLLRRLRRLRLLRRRLLRLRR", "iimiiiimimiimiiimiimiiiiim", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"한손혹사1", "RRLRRLRLRLRLRRLRLRRLRRRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업혹사1", "RRLRLRLRRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"이복역단혹사1", "RLRLLRLRLRLRLLRLRLLRLRLRLR", "iiimmimmiimiimimmiiimmimii", "RLLLLLLLLLLLLLLLLLLLLRLLLL"},
        Hands{"한손혹사2", "RRLRRLRLRLRLRRLRLRRLRRRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업혹사2", "RRLRLRLRRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"이복역단혹사2", "RLRLLRLRLRLRLLRLRLLRLRLRLR", "iiimmimmiimiimimmiiimmimii", "RLLLLLLLLLLLLLLLLLLLLRLLLL"},
        Hands{"부분양타", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"분업부분양타", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"이복역단부분양타", "LRLRLRLRLRLRLRLRLRLRLRLRLR", "iiimmimmiimiimimmiiimmimii", "LLLLLLLLLLLLLLLLLLLLLLLLLL"},
        Hands{"완전양타", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        // Double strokes: AssignHands gives one hit per motion, the hands of 부분양타 (the cut is MeasureStyle's).
        Hands{"롤처리", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        // Sticks: the hands of the way with keys of the same name.
        Hands{"마이바찌한손혹사1", "RRLRRLRLRLRLRRLRLRRLRRRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"마이바찌분업혹사1", "RRLRLRLRRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"마이바찌이복역단혹사1", "RLRLLRLRLRLRLLRLRLLRLRLRLR", "iiimmimmiimiimimmiiimmimii", "RLLLLLLLLLLLLLLLLLLLLRLLLL"},
        Hands{"마이바찌부분양타", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
        Hands{"마이바찌분업부분양타", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRLLRLLRRLRRLRLLRRRLLRLRR"},
        Hands{"마이바찌이복역단부분양타", "LRLRLRLRLRLRLRLRLRLRLRLRLR", "iiimmimmiimiimimmiiimmimii", "LLLLLLLLLLLLLLLLLLLLLLLLLL"},
        Hands{"마이바찌롤처리", "RLRLRLRLRLRLRLRLRLRLRLRLRL", "iiimmimmiimiimimmiiimmimii", "RRRRRRRRRRRRRRRRRRRRRRRRRR"},
    };

    std::string Letters(const std::vector<int> &values, std::string_view letters)
    {
        std::string text;
        for (const int value : values)
            text += letters[static_cast<std::size_t>(value)];
        return text;
    }

    void EveryWayOfPlayingGivesItsHands()
    {
        const MeasuredChart measured(MixedChart());
        Check(PlayStyles().size() == ExpectedHands.size(), "Every way of playing is checked.");
        for (std::size_t index = 0; index < ExpectedHands.size(); ++index)
        {
            const auto &expected = ExpectedHands[index];
            const auto &style = PlayStyles()[index];
            Check(style.name == expected.name, "The ways of playing come in their order.");
            Check(FindPlayStyle(expected.name) == &style, "And are found by their name.");
            const auto plan = AssignHands(measured.result.notes, measured.tempo, style);
            const auto hands = Letters(plan.hands, "RL"), fingers = Letters(plan.fingers, "im");
            Check(hands == expected.hands, std::format("{} hands: {} got {}", expected.name, expected.hands, hands));
            Check(fingers == expected.fingers, std::format("{} fingers: got {}", expected.name, fingers));
            Check(Letters(plan.startHands, "RL") == expected.startHands, std::format("{} start hands", expected.name));
        }
        Check(FindPlayStyle("없는 타법") == nullptr, "An unknown name finds nothing.");
    }

    // Seven dons whose gap changes from the 16th note to the 24th note after the third, two kats and three dons a
    // beat apart. 1 (a roll or turns that start anew where the gap changes) hits the fourth don with the starting
    // hand or finger again; 2 goes on through the fast notes. Neither rolls the notes a beat apart, and a change
    // of colour starts the roll anew for both.
    void TheFirstKindStartsTheRollAnewWhereTheGapChanges()
    {
        const MeasuredChart measured(
            {"Taiko", Gapped("dddddddkkddd", {60.0, 60.0, 60.0, 40.0, 40.0, 40.0, 60.0, 60.0, 120.0, 120.0, 120.0})});
        Check(measured.tempo.fastRuns.size() == 1 && IsRange(measured.tempo.fastRuns[0], 0, 9), "Nine fast notes.");
        struct Plan
        {
            std::string_view name;
            std::string_view hands;
            std::string_view fingers;
        };
        constexpr std::array plans{
            Plan{"롤링1", "RLRRLRLRLRRR", "iiiiiiimmiii"},     Plan{"롤링2", "RLRLRLRRLRRR", "iiiiiiimmiii"},
            Plan{"분업롤링1", "RLRRLRLLRRRR", "iiiiiiimmiii"}, Plan{"분업롤링2", "RLRLRLRLRRRR", "iiiiiiimmiii"},
            Plan{"kkdd1", "RRRRRRRLLRRR", "imiimimimiii"},     Plan{"kkdd2", "RRRRRRRLLRRR", "imimimiimiii"},
            Plan{"한손혹사1", "RLRRLRLRLRRR", "iiiiiiimmiii"}, Plan{"한손혹사2", "RLRLRLRLRRRR", "iiiiiiimmiii"},
        };
        for (const auto &expected : plans)
        {
            const auto *style = FindPlayStyle(expected.name);
            Check(style != nullptr, std::format("{} is a way of playing.", expected.name));
            const auto plan = AssignHands(measured.result.notes, measured.tempo, *style);
            const auto hands = Letters(plan.hands, "RL"), fingers = Letters(plan.fingers, "im");
            Check(hands == expected.hands, std::format("{} hands: {} got {}", expected.name, expected.hands, hands));
            Check(fingers == expected.fingers,
                  std::format("{} fingers: {} got {}", expected.name, expected.fingers, fingers));
        }

        // Fast notes at one gap: the two kinds are the same way of playing.
        const MeasuredChart even({"Taiko", Pattern("dddkkdkkddk", 6, 60.0)});
        const std::array<std::array<std::string_view, 2>, 3> pairs{
            {{"롤링1", "롤링2"}, {"분업롤링1", "분업롤링2"}, {"kkdd1", "kkdd2"}}};
        for (const auto &pair : pairs)
        {
            const auto first = AssignHands(even.result.notes, even.tempo, *FindPlayStyle(pair[0]));
            const auto second = AssignHands(even.result.notes, even.tempo, *FindPlayStyle(pair[1]));
            Check(first.hands == second.hands && first.fingers == second.fingers,
                  std::format("{} and {} are the same at one gap.", pair[0], pair[1]));
            const auto &one = StyleOf(even, pair[0]), &two = StyleOf(even, pair[1]);
            CheckNear(one.peakPhysical, two.peakPhysical, 1e-12, "And measure the same");
        }
    }

    // A hand's hits are measured the way one hand playing only them is: one hand, per colour and both hands in turn
    // give the levels of the one-hand graphs, the off hand's divided by its share of the main hand's speed. Not in
    // 완전양타: there the off hand counts as fast as the main hand.
    void AHandIsMeasuredAsOneHandPlayingItsHits()
    {
        const MeasuredChart measured(MixedChart());
        const double offHand = measured.parameters.offHandFactor;
        const auto &oneHand = StyleOf(measured, "원핸드"), &perColour = StyleOf(measured, "분업원핸드");
        const auto &turns = StyleOf(measured, "완전양타");
        std::size_t offHandTurns = 0;
        for (std::size_t index = 0; index < measured.result.notes.size(); ++index)
        {
            const auto &note = measured.result.notes[index];
            CheckNear(oneHand.notes[index].handLevel, note.level, 1e-9, "One hand");
            CheckNear(oneHand.notes[index].physical, note.level, 1e-9, "One hand has one line");
            const double katHand = note.finger == MiddleFinger ? offHand : 1.0;
            CheckNear(perColour.notes[index].handLevel * katHand, note.perColourLevel, 1e-9, "Per colour");
            CheckNear(turns.notes[index].handLevel, note.alternatingLevel, 1e-9, "Both hands in turn, the off hand as it is");
            offHandTurns += note.alternatingHand == OffHand ? 1 : 0;
        }
        Check(offHandTurns > 0 && offHand < 1.0, "The off hand took notes, and would have been slower.");
        Check(TraitsOf(*FindPlayStyle("완전양타")).offHand.name == "even", "완전양타 is listed with even hands.");
        Check(TraitsOf(*FindPlayStyle("부분양타")).offHand.name == "slower", "No other way of playing is.");
        CheckNear(oneHand.peakPhysical, measured.result.peakLevel, 1e-9, "The highest physical value");
    }

    // Between two of its hits a hand's line is read off the straight line between them, and the physical value of
    // a hit is the larger of the two hands' lines there. A hand that rests has no value.
    void AHandsLineRunsBetweenItsHits()
    {
        const MeasuredChart measured({"Taiko", Pattern("d", 20, 60.0)});
        const auto &turns = StyleOf(measured, "완전양타");
        for (std::size_t index = 3; index + 1 < turns.notes.size(); ++index)
        {
            const auto &note = turns.notes[index];
            const std::size_t own = static_cast<std::size_t>(note.hand), other = HandCount - 1 - own;
            const double between = (turns.notes[index - 1].handLevel + turns.notes[index + 1].handLevel) / 2.0;
            CheckNear(note.handLevels[own], note.handLevel, 1e-12, "The hand's own level at its hit");
            CheckNear(note.handLevels[other], between, 1e-9, "The other hand halfway between its hits");
            CheckNear(note.physical, std::max(note.handLevel, between), 1e-12, "The larger of the two");
        }
        // Two pairs two seconds apart: each hand rests between its hits.
        const MeasuredChart rested({"Taiko", Gapped("dddd", {60.0, 2000.0, 60.0})});
        const auto &apart = StyleOf(rested, "완전양타");
        CheckNear(apart.notes[1].handLevels[MainHand], 0.0, 1e-12, "The main hand rests at the off hand's first hit");
        CheckNear(apart.notes[2].handLevels[OffHand], 0.0, 1e-12, "The off hand rests at the main hand's second hit");
        StyleParameters patient;
        patient.handRestMs = 3000.0;
        const MeasuredChart joined({"Taiko", Gapped("dddd", {60.0, 2000.0, 60.0})}, patient);
        const auto &line = StyleOf(joined, "완전양타");
        Check(line.notes[2].handLevels[OffHand] > 0.0, "A longer limit draws the line across the rest.");
    }

    // k d d with both hands in turn: every other k d d starts on the off hand, and a reading point on the wrong
    // hand weighs twice, with the hits read with it.
    void AReadOnTheWrongHandWeighsMore()
    {
        StyleParameters parameters;
        parameters.readingWindowMs = 0.0;
        const MeasuredChart measured({"Taiko", Pattern("kdd", 4, 100.0)}, parameters);
        const auto &turns = StyleOf(measured, "완전양타"), &oneHand = StyleOf(measured, "원핸드");
        for (std::size_t index = 0; index < turns.notes.size(); ++index)
        {
            const bool isOff = (index / 3) % 2 == 1;
            const double speed = measured.reading.notes[index].speed;
            Check(turns.notes[index].isOffHandRead == isOff, "Every other k d d is read on the off hand.");
            CheckNear(turns.notes[index].readingSpeed, speed * (isOff ? 2.0 : 1.0), 1e-9, "Twice the reading speed");
            CheckNear(turns.notes[index].reading, turns.notes[index].readingSpeed, 1e-12, "No window: the speed itself");
            Check(!oneHand.notes[index].isOffHandRead, "One hand is never on the wrong hand.");
            CheckNear(oneHand.notes[index].reading, speed, 1e-12, "One hand reads at the plain speed");
        }
        StyleParameters heavy = parameters;
        heavy.offHandReadingWeight = 3.0;
        const MeasuredChart heavier({"Taiko", Pattern("kdd", 4, 100.0)}, heavy);
        CheckNear(StyleOf(heavier, "완전양타").notes[3].readingSpeed, 3.0 * measured.reading.notes[3].speed, 1e-9,
                  "The weight is a number of the file");
    }

    // The reading speed averaged over the time from `fromMs` to `toMs`, straight from its definition: the speed of
    // a hit holds from that hit to the next one.
    double AverageSpeed(const MeasuredChart &measured, const StyleResult &style, double fromMs, double toMs)
    {
        double area = 0.0;
        for (std::size_t index = 0; index + 1 < style.notes.size(); ++index)
        {
            const double startMs = std::max(Milliseconds(measured.result.notes[index].time), fromMs);
            const double endMs = std::min(Milliseconds(measured.result.notes[index + 1].time), toMs);
            if (endMs > startMs)
                area += style.notes[index].readingSpeed * (endMs - startMs);
        }
        return area / (toMs - fromMs);
    }

    // The reading value of a hit is its reading speed averaged over the window before and after it, cut at the
    // first and the last hit.
    void TheReadingValueIsTheSpeedAveragedOverTime()
    {
        const MeasuredChart measured(MixedChart());
        const double windowMs = measured.styleParameters.readingWindowMs;
        const double firstMs = Milliseconds(measured.result.notes.front().time);
        const double lastMs = Milliseconds(measured.result.notes.back().time);
        for (const std::string_view name : {"원핸드", "한손혹사2", "완전양타"})
        {
            const auto &style = StyleOf(measured, name);
            for (std::size_t index = 0; index < style.notes.size(); ++index)
            {
                const double timeMs = Milliseconds(measured.result.notes[index].time);
                const double expected = AverageSpeed(measured, style, std::max(timeMs - windowMs, firstMs),
                                                     std::min(timeMs + windowMs, lastMs));
                CheckNear(style.notes[index].reading, expected, 1e-9, "The average around the hit");
            }
        }
        // By hand. k d d three times at 100 ms: the groups read at 160, 90 and 0, each for 300 ms.
        StyleParameters narrow;
        narrow.readingWindowMs = 150.0;
        const MeasuredChart steps({"Taiko", Pattern("kdd", 3, 100.0)}, narrow);
        const auto &oneHand = StyleOf(steps, "원핸드");
        CheckNear(oneHand.notes[1].reading, 160.0, 1e-9, "Inside the first group, cut at the first hit");
        CheckNear(oneHand.notes[3].reading, (160.0 + 90.0) / 2.0, 1e-9, "Half the window before the step, half after");
        CheckNear(oneHand.notes[6].reading, 90.0 / 2.0, 1e-9, "A step down to nothing");
        CheckNear(oneHand.notes[8].reading, 0.0, 1e-9, "The last hit, cut at the end of the chart");
    }

    // The difficulty: the physical value squared over its base, put together with the reading value by the join
    // power 3, which leaves little of the smaller of the two.
    void TheDifficultyJoinsPhysicalAndReading()
    {
        const StyleParameters parameters;
        CheckNear(JoinedDifficulty(150.0, 0.0, parameters), 150.0, 1e-9, "The base keeps its number");
        CheckNear(JoinedDifficulty(300.0, 0.0, parameters), 600.0, 1e-9, "Twice the base counts four times");
        CheckNear(JoinedDifficulty(75.0, 0.0, parameters), 37.5, 1e-9, "Half the base counts a quarter");
        CheckNear(JoinedDifficulty(0.0, 200.0, parameters), 200.0, 1e-9, "Reading alone");
        CheckNear(JoinedDifficulty(300.0, 450.0, parameters), std::cbrt(600.0 * 600.0 * 600.0 + 450.0 * 450.0 * 450.0),
                  1e-9, "600 and 450 by their cubes");
        Check(JoinedDifficulty(300.0, 300.0, parameters) < 600.0 * 1.05, "A reading of half the physical side adds little");
        Check(JoinedDifficulty(300.0, 1200.0, parameters) > 1200.0, "A reading above the physical side stays whole");
        StyleParameters square;
        square.joinPower = 2.0;
        CheckNear(JoinedDifficulty(300.0, 450.0, square), 750.0, 1e-9, "A join power of 2: 600 and 450 at a right angle");
        StyleParameters plain;
        plain.physicalPower = 1.0;
        CheckNear(JoinedDifficulty(300.0, 0.0, plain), 300.0, 1e-9, "A power of 1 leaves the physical value");
        StyleParameters sum;
        sum.physicalPower = 1.0;
        sum.joinPower = 1.0;
        CheckNear(JoinedDifficulty(300.0, 400.0, sum), 700.0, 1e-9, "A join power of 1 adds the two");
        StyleParameters other;
        other.physicalBase = 200.0;
        CheckNear(JoinedDifficulty(300.0, 0.0, other), 450.0, 1e-9, "Another base");

        const MeasuredChart measured(MixedChart());
        for (const auto &style : measured.styles)
        {
            double sumOfAll = 0.0, peak = 0.0;
            for (const auto &note : style.notes)
            {
                const double side = note.physical * note.physical / 150.0;
                CheckNear(note.difficulty, std::cbrt(side * side * side + note.reading * note.reading * note.reading),
                          1e-9, "Every hit is joined that way");
                sumOfAll += note.difficulty;
                peak = std::max(peak, note.difficulty);
            }
            CheckNear(style.peakDifficulty, peak, 1e-12, "The highest difficulty");
            CheckNear(style.meanDifficulty, sumOfAll / static_cast<double>(style.notes.size()), 1e-9, "The mean");
        }
    }

    // 100 hits with the difficulties 1 to 100 in no order: the value a share of them lie above.
    void ListedDifficultiesAreRanksFromTheEasiest()
    {
        StyleResult result;
        for (int index = 0; index < 100; ++index)
        {
            StyleNote note;
            note.difficulty = static_cast<double>((index * 37) % 100 + 1);
            result.notes.push_back(note);
        }
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 0.5), 51.0, 1e-12, "The median: half of the hits lie below it");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 0.10), 91.0, 1e-12, "The value 10 % of the hits reach");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 0.05), 96.0, 1e-12, "The value 5 % of the hits reach");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 0.01), 100.0, 1e-12, "The value 1 % of the hits reach");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 0.0), 100.0, 1e-12, "No share: the hardest hit");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 1.0), 1.0, 1e-12, "Every hit: the easiest hit");
        CheckNear(ValueExceededBy(result, &StyleNote::difficulty, 7.0), 1.0, 1e-12, "A share past 1 counts as 1");
        CheckNear(ValueExceededBy({}, &StyleNote::difficulty, 0.5), 0.0, 1e-12, "No hits, no difficulty");

        result.notes[0].physical = 7.0;
        CheckNear(ValueExceededBy(result, &StyleNote::physical, 0.01), 7.0, 1e-12, "The physical value is ranked alone");
        CheckNear(ValueExceededBy(result, &StyleNote::reading, 0.01), 0.0, 1e-12, "And so is the reading value");

        StyleResult mostlyRest = result;
        for (int index = 0; index < 900; ++index)
            mostlyRest.notes.push_back({});
        CheckNear(ValueExceededBy(mostlyRest, &StyleNote::difficulty, 0.5), 0.0, 1e-12, "Easy stretches pull the median down");
        CheckNear(ValueExceededBy(mostlyRest, &StyleNote::difficulty, 0.01), 91.0, 1e-12, "But the hardest hundredth stays hard");
    }

    void StyleNumbersAreReadFromTheFile()
    {
        std::istringstream text("off_hand_reading_weight = 1.5\nreading_window_ms = 250\nhand_rest_ms = 800\n"
                                "physical_base = 200\nphysical_power = 1.5\njoin_power = 3\nbeat_times = 3\n"
                                "tempo_window_ms = 2000\ncommon_gap_share = 0.3\nslowest_beat_bpm = 150\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "The names of the ways of playing are known.");
        CheckNear(file.style.offHandReadingWeight, 1.5, 1e-12, "off_hand_reading_weight");
        CheckNear(file.style.readingWindowMs, 250.0, 1e-12, "reading_window_ms");
        CheckNear(file.style.handRestMs, 800.0, 1e-12, "hand_rest_ms");
        CheckNear(file.style.physicalBase, 200.0, 1e-12, "physical_base");
        CheckNear(file.style.physicalPower, 1.5, 1e-12, "physical_power");
        CheckNear(file.style.joinPower, 3.0, 1e-12, "join_power");
        CheckNear(file.style.tempo.beatTimes, 3.0, 1e-12, "beat_times");
        CheckNear(file.style.tempo.windowMs, 2000.0, 1e-12, "tempo_window_ms");
        CheckNear(file.style.tempo.commonShare, 0.3, 1e-12, "common_gap_share");
        CheckNear(file.style.tempo.slowestBeatBpm, 150.0, 1e-12, "slowest_beat_bpm");

        std::istringstream unusable("physical_base = 0\nturn_reads = 2\n");
        const auto reset = ReadParameters(unusable);
        Check(reset.problems.size() == 1 && AreUsable(reset.style), "Unusable numbers fall back.");
        CheckNear(reset.style.physicalBase, StyleParameters{}.physicalBase, 1e-12, "The default base");
        CheckNear(reset.reading.turnReads, 2.0, 1e-12, "The reading numbers stay as read");
    }

    void EmptyChartsHaveNoStyleValues()
    {
        const MeasuredChart none({"Taiko", {}});
        Check(none.styles.size() == PlayStyles().size(), "Every way of playing has a result.");
        for (const auto &style : none.styles)
        {
            Check(style.notes.empty(), "No hits, no notes.");
            CheckNear(style.meanDifficulty, 0.0, 1e-12, "And no difficulty");
        }
        const MeasuredChart one({"Taiko", Pattern("d", 1)});
        CheckNear(StyleOf(one, "완전양타").notes[0].difficulty, 0.0, 1e-12, "A single note is no load");
    }

    void ReportListsTheWaysOfPlaying()
    {
        const MeasuredChart measured(MixedChart());
        const auto input = measured.Report("t", "v");
        const auto html = ReportHtml(input);
        Check(html.find("타법별 난이도") != std::string::npos, "The ways of playing have a table.");
        for (const auto &style : PlayStyles())
            Check(html.find(std::format("<tr><td>{}</td>", style.name)) != std::string::npos, "Each has a row.");
        for (const auto &listed : ListedShares)
            Check(html.find(std::format("<th>{}</th>", listed.title)) != std::string::npos, "Each listed share has a column.");
        for (const auto &value : ListedValues)
            Check(html.find(std::format("<th colspan=\"4\">{}</th>", value.title)) != std::string::npos,
                  "Physical, reading and difficulty each have those columns.");
        Check(html.find("최종 평균") == std::string::npos, "The mean is not listed.");
        Check(html.find("피지컬 기준") != std::string::npos, "Their numbers are listed.");
        const auto json = StyleDataJson(input);
        Check(json.find("\"styles\":{\"원핸드\":{\"h\":[0,0,0,") != std::string::npos, "The data holds the hands.");
        Check(json.find("\"완전양타\":{\"h\":[0,1,0,1,") != std::string::npos, "Of every way of playing.");
        Check(json.find("\"final\":[") != std::string::npos, "And the difficulty.");
    }

    // A kat, then seven dons 43 ms apart (16th notes twice as fast as the 86 ms around them), then dons 86 ms apart:
    // the spot of Rock The House the mono buzz was settled on. 良 is ±32 ms and 可 ±74 ms there.
    constexpr double BuzzGapMs = 43.0, BuzzBeatMs = 86.0, BuzzGreatMs = 32.0, BuzzOkMs = 74.0;
    ChartInput BuzzChart(double afterMs)
    {
        return {"Taiko", Gapped("kddddddddd", {BuzzBeatMs, BuzzGapMs, BuzzGapMs, BuzzGapMs, BuzzGapMs, BuzzGapMs, BuzzGapMs,
                                               afterMs, BuzzBeatMs})};
    }

    // A buzz that counts in full whatever the length of the run.
    BuzzWindow AllOfIt(double widthMs, double restMs)
    {
        return {.widthMs = widthMs, .restMs = restMs, .fromHits = 0.0, .fullHits = 1.0};
    }

    void SameColourFastNotesInsideTheWindowAreOneMotion()
    {
        const MeasuredChart measured(BuzzChart(BuzzBeatMs));
        const auto leadersWith = [&measured](double widthMs, double restMs) {
            return PlanBuzzes(measured.result.notes, measured.tempo, AllOfIt(widthMs, restMs));
        };
        const double rest = 1.2 * BuzzOkMs;
        const auto great = leadersWith(2.0 * BuzzGreatMs, rest), ok = leadersWith(2.0 * BuzzOkMs, rest);
        Check(great.leaders == std::vector<std::size_t>{0, 1, 1, 3, 3, 5, 5, 7, 8, 9}, "Within 良 (64 ms) the dons go two at a time.");
        Check(ok.leaders == std::vector<std::size_t>{0, 1, 1, 1, 1, 5, 5, 5, 8, 9}, "Within 可 (148 ms) four at a time.");
        Check(great.buzzes && ok.buzzes, "Both buzz.");
        Check(ok.unrested == std::vector<std::size_t>{8}, "86 ms after the run is sooner than 可 x 1.2: the next hit is not rested.");
        const auto none = leadersWith(0.0, rest), narrow = leadersWith(BuzzGapMs - 1.0, rest);
        Check(!none.buzzes && !narrow.buzzes && none.unrested.empty(), "No width, or one narrower than the gap, buzzes nothing.");
        Check(narrow.leaders == std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}, "Then every hit stands for itself.");
        const MeasuredChart rested(BuzzChart(2.0 * BuzzBeatMs));
        Check(PlanBuzzes(rested.result.notes, rested.tempo, AllOfIt(2.0 * BuzzOkMs, rest)).unrested.empty(),
              "172 ms after the run is rest enough.");
        // Two colours in turn are never one motion, however close.
        const MeasuredChart turns({"Taiko", Gapped("dkdkdkdkd", {43, 43, 43, 43, 86, 86, 86, 86})});
        Check(!PlanBuzzes(turns.result.notes, turns.tempo, AllOfIt(148.0, rest)).buzzes, "Only one colour is buzzed.");
    }

    void BuzzedHitsAreOneHitToTheHands()
    {
        const auto stylesOf = [](const MeasuredChart &measured, const BuzzWindow &buzz) {
            return MeasureStyles({measured.result.notes, measured.reading, measured.tempo, measured.parameters,
                                  measured.styleParameters, buzz});
        };
        const BuzzWindow ok = AllOfIt(2.0 * BuzzOkMs, 1.2 * BuzzOkMs);
        const MeasuredChart soon(BuzzChart(BuzzBeatMs)), rested(BuzzChart(2.0 * BuzzBeatMs));
        const auto buzzed = stylesOf(soon, ok), restedBuzzed = stylesOf(rested, ok);
        for (std::size_t style = 0; style < buzzed.size(); ++style)
        {
            const auto &plain = soon.styles[style].notes, &notes = buzzed[style].notes;
            const std::string name(buzzed[style].name);
            // Double strokes are not buzzed (StrokeTests).
            if (FindPlayStyle(name)->doubleStrokes)
                continue;
            for (const std::size_t follower : {2, 3, 4, 6, 7})
            {
                const std::size_t leader = follower < 5 ? 1 : 5;
                Check(notes[follower].hand == notes[leader].hand, name + ": a buzzed hit has the hand of its motion's first hit.");
                CheckNear(notes[follower].handLevel, notes[leader].handLevel, 1e-12, name + ": and its level");
            }
            // Two motions 172 ms apart instead of seven hits 43 ms apart.
            Check(notes[5].physical < plain[5].physical, name + ": the buzzed run is easier on the hands.");
            CheckNear(notes[8].physical, plain[8].physical, 1e-12, name + ": the hit too soon after the run keeps its own value");
            Check(restedBuzzed[style].notes[8].physical < rested.styles[style].notes[8].physical,
                  name + ": a rested hit after the run is measured with the buzz.");
            for (std::size_t index = 0; index < notes.size(); ++index)
                CheckNear(notes[index].readingSpeed / (notes[index].isOffHandRead ? 2.0 : 1.0),
                          plain[index].readingSpeed / (plain[index].isOffHandRead ? 2.0 : 1.0), 1e-9,
                          name + ": the reading of the chart is not buzzed");
        }
        auto report = soon.Report("t", "v");
        report.buzzes = PlanBuzzes(soon.result.notes, soon.tempo, ok);
        const auto json = StyleDataJson(report);
        Check(json.find("\"mono_buzz\":[0,1,1,1,1,5,5,5,8,9],\"mono_buzz_strength\":[0.0000,1.0000,1.0000,1.0000,1.0000,1.0000,1.0000,1.0000,0.0000,0.0000],\"mono_buzz_unrested\":[8]") != std::string::npos,
              "The data names the first hit of every hit's motion and the hits that come too soon.");
        const auto untouched = stylesOf(soon, AllOfIt(0.0, 1.2 * BuzzOkMs));
        for (std::size_t style = 0; style < untouched.size(); ++style)
        {
            for (std::size_t index = 0; index < untouched[style].notes.size(); ++index)
                CheckNear(untouched[style].notes[index].difficulty, soon.styles[style].notes[index].difficulty, 1e-12,
                          "Without a width nothing changes");
        }
        const MeasuredChart mixed(MixedChart());
        const auto mixedBuzzed = stylesOf(mixed, AllOfIt(1.0, 1.2 * BuzzOkMs));
        for (std::size_t style = 0; style < mixedBuzzed.size(); ++style)
            CheckNear(mixedBuzzed[style].peakDifficulty, mixed.styles[style].peakDifficulty, 1e-12,
                      "A chart without hits that close is measured as before");

        std::istringstream text("mono_buzz_width = 2\nmono_buzz_rest = 1.5\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "The buzz numbers are read from the file.");
        CheckNear(file.buzzWidth, 2.0, 1e-12, "mono_buzz_width");
        CheckNear(file.buzzRest, 1.5, 1e-12, "mono_buzz_rest");
        std::istringstream bad("mono_buzz_width = -1\n");
        const auto fallen = ReadParameters(bad);
        Check(fallen.problems.size() == 1, "A width below 0 is a problem.");
        CheckNear(fallen.buzzWidth, 1.5, 1e-12, "And the default is used: one and a half sides of the window");
    }

    // A kat, then `hits` dons 43 ms apart, then a don 172 ms later and one more.
    ChartInput RunChart(std::size_t hits)
    {
        std::string colours = "k";
        std::vector<double> gaps{BuzzBeatMs};
        colours.append(hits, 'd');
        gaps.insert(gaps.end(), hits - 1, BuzzGapMs);
        colours += "dd";
        gaps.insert(gaps.end(), {2.0 * BuzzBeatMs, BuzzBeatMs});
        return {"Taiko", Gapped(colours, gaps)};
    }

    void TheBuzzCountsByTheLengthOfTheRun()
    {
        const BuzzWindow window{.widthMs = 2.0 * BuzzOkMs, .restMs = 1.2 * BuzzOkMs};
        CheckNear(BuzzStrength(7, window), 0.0, 1e-12, "Up to 7 hits none of the buzz counts");
        CheckNear(BuzzStrength(2, window), 0.0, 1e-12, "Two hits");
        const auto likely = [](double hits) { return 1.0 / (1.0 + std::exp(-(hits - 17.0) / 3.0)); };
        const auto stretched = [&likely](double hits) { return (likely(hits) - likely(7.0)) / (likely(31.0) - likely(7.0)); };
        CheckNear(BuzzStrength(8, window), stretched(8.0), 1e-12, "At 8 hits it starts");
        Check(BuzzStrength(8, window) < 0.02, "Slowly.");
        CheckNear(BuzzStrength(17, window), stretched(17.0), 1e-12, "At 17 hits about half of it counts");
        CheckNear(BuzzStrength(17, window), 0.5, 0.02, "About half");
        CheckNear(BuzzStrength(31, window), 1.0, 1e-12, "At 31 hits all of it counts");
        CheckNear(BuzzStrength(65, window), 1.0, 1e-12, "And past them");
        double before = 0.0, step = 0.0;
        for (std::size_t hits = 8; hits <= 31; ++hits)
        {
            const double strength = BuzzStrength(hits, window);
            Check(strength > before, "It grows: " + std::to_string(hits));
            // The steps grow up to the middle length and shrink after it.
            Check(hits == 8 || (hits <= 17) == (strength - before > step), "It turns at 17 hits: " + std::to_string(hits));
            step = strength - before;
            before = strength;
        }
        Check(!AreUsable(BuzzWindow{.fromHits = 31.0, .fullHits = 7.0}), "The lengths must rise.");
        Check(!AreUsable(BuzzWindow{.spreadHits = 0.0}), "The spread must be above 0.");

        const auto stylesOf = [](const MeasuredChart &measured, const BuzzWindow &buzz) {
            return MeasureStyles({measured.result.notes, measured.reading, measured.tempo, measured.parameters,
                                  measured.styleParameters, buzz});
        };
        const MeasuredChart seven(RunChart(7)), nine(RunChart(9)), longRun(RunChart(33));
        const auto sevenPlan = PlanBuzzes(seven.result.notes, seven.tempo, window);
        Check(!sevenPlan.buzzes, "A run of 7 is not buzzed.");
        const auto sevenBuzzed = stylesOf(seven, window);
        for (std::size_t style = 0; style < sevenBuzzed.size(); ++style)
            CheckNear(sevenBuzzed[style].peakDifficulty, seven.styles[style].peakDifficulty, 1e-12, "And is measured as before");

        const auto ninePlan = PlanBuzzes(nine.result.notes, nine.tempo, window);
        const double share = BuzzStrength(9, window);
        Check(ninePlan.buzzes, "A run of 9 is buzzed.");
        CheckNear(ninePlan.strengths[5], share, 1e-12, "With the strength of 9 hits");
        CheckNear(ninePlan.strengths[0], 0.0, 1e-12, "And none outside the run");
        const auto partly = stylesOf(nine, window), fully = stylesOf(nine, AllOfIt(window.widthMs, window.restMs));
        const auto longPartly = stylesOf(longRun, window);
        const auto longFully = stylesOf(longRun, AllOfIt(window.widthMs, window.restMs));
        for (std::size_t style = 0; style < partly.size(); ++style)
        {
            const std::string name(partly[style].name);
            // Hit 9 is the last of the run, hit 10 the one after it (rested).
            for (const std::size_t index : {std::size_t{5}, std::size_t{9}, std::size_t{10}})
            {
                const double plain = nine.styles[style].notes[index].handLevel, all = fully[style].notes[index].handLevel;
                CheckNear(partly[style].notes[index].handLevel, std::lerp(plain, all, share), 1e-9,
                          name + ": the level lies that share of the way to the buzzed one");
            }
            CheckNear(longPartly[style].peakDifficulty, longFully[style].peakDifficulty, 1e-9,
                      name + ": a run of 33 is buzzed in full");
        }

        std::istringstream text("mono_buzz_from_hits = 3\nmono_buzz_full_hits = 15\nmono_buzz_mid_hits = 9\nmono_buzz_spread_hits = 2\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "The lengths, the middle and the spread are read from the file.");
        const auto read = BuzzFor(file, OsuTaikoWindows(6.0), 74.0);
        CheckNear(BuzzStrength(9, read), 0.5, 1e-12, "Half at the middle of lengths as far on either side of it");
        const double low = 1.0 / (1.0 + std::exp(3.0)), high = 1.0 / (1.0 + std::exp(-3.0));
        CheckNear(BuzzStrength(11, read), (1.0 / (1.0 + std::exp(-1.0)) - low) / (high - low), 1e-12, "With the spread of the file");
        std::istringstream bad("mono_buzz_full_hits = 5\n");
        const auto fallen = ReadParameters(bad);
        Check(fallen.problems.size() == 1, "Lengths that do not rise are a problem.");
        CheckNear(fallen.buzzFullHits, 31.0, 1e-12, "And the defaults are used");
    }

    void TheOutputListsTheKindsTheValuesAndTheSettings()
    {
        struct Row
        {
            std::string_view style, hands, fingers, roll, rollRange, turns, turnStart;
        };
        const std::vector<Row> rows{
            {"원핸드", "main", "by_colour", "none", "none", "none", "none"},
            {"분업롤링1", "by_colour", "by_colour", "hands", "even_fast", "none", "none"},
            {"kkdd2", "by_colour", "one", "fingers", "fast", "none", "none"},
            {"이복역단혹사1", "main", "by_colour", "none", "none", "even_fast", "off"},
            {"한손혹사2", "main", "by_colour", "none", "none", "fast", "own"},
            {"분업부분양타", "by_colour", "by_colour", "none", "none", "beat", "own"},
            {"완전양타", "main", "by_colour", "none", "none", "whole", "own"},
        };
        for (const auto &row : rows)
        {
            const auto *style = FindPlayStyle(row.style);
            Check(style != nullptr, "There is a way of playing named " + std::string(row.style));
            const auto traits = TraitsOf(*style);
            const bool same = traits.hands.name == row.hands && traits.fingers.name == row.fingers;
            const bool sameRoll = traits.roll.name == row.roll && traits.rollRange.name == row.rollRange;
            const bool sameTurns = traits.turns.name == row.turns && traits.turnStart.name == row.turnStart;
            Check(same && sameRoll && sameTurns, "The choices of " + std::string(row.style));
        }
        std::vector<std::string> kinds;
        for (const auto &style : PlayStyles())
        {
            const auto traits = TraitsOf(style);
            std::string kind;
            for (const auto &choice : {traits.hands, traits.fingers, traits.roll, traits.rollRange, traits.turns, traits.turnStart,
                                      traits.tool, traits.strokes, traits.offHand})
                kind += std::string(choice.name) + "/";
            Check(std::ranges::find(kinds, kind) == kinds.end(), "No two ways of playing are the same choices: " + kind);
            kinds.push_back(kind);
        }

        const MeasuredChart measured(MixedChart());
        auto input = measured.Report("t", "v");
        input.settings = NamedValues(ParameterFile{});
        const auto json = StyleDataJson(input);
        for (const std::string_view part :
             {"\"style_names\":[\"원핸드\",\"분업원핸드\",\"롤링1\",", "\"style_traits\":{\"원핸드\":{\"hands\":\"main\",",
              "\"kkdd1\":{\"hands\":\"by_colour\",\"fingers\":\"one\",\"roll\":\"fingers\",\"roll_range\":\"even_fast\",",
              "\"listed_shares\":[0.5,0.1,0.05,0.01]", "\"peak_physical\":", "\"peak_reading\":",
              "\"listed\":{\"physical\":[", "],\"reading\":[", "],\"difficulty\":[",
              "\"parameters\":{\"speed_power\":8,", "\"mash_judgement\":\"none\"", "\"recovery\":\"1.25:0.01 1.5:0.1 ",
              "\"physical_base\":150,", "\"gauge_level\":9,", "\"level_high\":70,", "\"star_bend\":109,", "\"mono_buzz_rest\":1.2,", "\"mono_buzz_mid_hits\":17,", "\"mono_buzz_spread_hits\":3}"})
            Check(json.find(part) != std::string::npos, "The data holds " + std::string(part));
        const auto &first = measured.styles.front();
        Check(json.find(std::format("\"peak_physical\":{:.4f},\"peak_reading\":{:.4f},\"listed\":{{\"physical\":[{:.4f},",
                                    first.peakPhysical, first.peakReading,
                                    ValueExceededBy(first, &StyleNote::physical, ListedShares[0].share))) !=
                  std::string::npos,
              "The peaks and the listed values are those of the way of playing.");
        const auto &hit = first.notes.front();
        Check(json.find(std::format("\"hand_levels\":[[{:.4f},", hit.handLevels[0])) != std::string::npos,
              "Each hand's physical line is in the data, the main hand first.");
        Check(json.find(std::format("],[{:.4f},", hit.handLevels[1])) != std::string::npos, "And the off hand's.");
        const auto html = ReportHtml(input);
        Check(html.find("<h2>타법 종류</h2>") != std::string::npos, "The report lists the kinds.");
        Check(html.find("<tr><td>kkdd1</td><td>색마다 한 손</td><td>손마다 한 키</td><td>두 손가락</td>"
                        "<td>간격이 고른 연타</td><td>없음</td><td>없음</td><td>키보드</td><td>1타</td><td>느림</td></tr>") != std::string::npos,
              "With the choices of each.");
        Check(html.find("<tr><td>speed_power</td><td>8</td></tr>") != std::string::npos, "And the settings.");
    }
} // namespace

TestList StyleTests()
{
    return {
        {"TheBeatGapIsReadFromTheGapsThatComeOften", TheBeatGapIsReadFromTheGapsThatComeOften},
        {"EveryWayOfPlayingGivesItsHands", EveryWayOfPlayingGivesItsHands},
        {"TheFirstKindStartsTheRollAnewWhereTheGapChanges", TheFirstKindStartsTheRollAnewWhereTheGapChanges},
        {"AHandIsMeasuredAsOneHandPlayingItsHits", AHandIsMeasuredAsOneHandPlayingItsHits},
        {"AHandsLineRunsBetweenItsHits", AHandsLineRunsBetweenItsHits},
        {"AReadOnTheWrongHandWeighsMore", AReadOnTheWrongHandWeighsMore},
        {"TheReadingValueIsTheSpeedAveragedOverTime", TheReadingValueIsTheSpeedAveragedOverTime},
        {"TheDifficultyJoinsPhysicalAndReading", TheDifficultyJoinsPhysicalAndReading},
        {"ListedDifficultiesAreRanksFromTheEasiest", ListedDifficultiesAreRanksFromTheEasiest},
        {"StyleNumbersAreReadFromTheFile", StyleNumbersAreReadFromTheFile},
        {"EmptyChartsHaveNoStyleValues", EmptyChartsHaveNoStyleValues},
        {"ReportListsTheWaysOfPlaying", ReportListsTheWaysOfPlaying},
        {"TheOutputListsTheKindsTheValuesAndTheSettings", TheOutputListsTheKindsTheValuesAndTheSettings},
        {"SameColourFastNotesInsideTheWindowAreOneMotion", SameColourFastNotesInsideTheWindowAreOneMotion},
        {"BuzzedHitsAreOneHitToTheHands", BuzzedHitsAreOneHitToTheHands},
        {"TheBuzzCountsByTheLengthOfTheRun", TheBuzzCountsByTheLengthOfTheRun},
    };
}
