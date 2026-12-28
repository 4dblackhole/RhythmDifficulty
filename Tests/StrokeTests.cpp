#include "StrokeTests.h"
#include "ChartMeasure.h"
#include "DoubleStrokes.h"
#include "NoteTiming.h"
#include "ParameterFile.h"
#include "PlayStyle.h"
#include "StyleDifficulty.h"
#include <chrono>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    // 16th notes at BPM 375: fast enough that both windows of OD 6 cover the gap.
    constexpr double FastGapMs = 40.0;
    // Slow notes before and after a pattern, so that the tempo around it reads the pattern as fast notes.
    constexpr std::size_t SlowHits = 8;
    constexpr double SlowTimes = 4.0;

    // `pattern` every `gapMs` between slow dons.
    ChartInput Framed(std::string_view pattern, double gapMs)
    {
        std::string colours(SlowHits, 'd');
        std::vector<double> gapsMs(SlowHits, gapMs * SlowTimes);
        colours += pattern;
        gapsMs.insert(gapsMs.end(), pattern.size() - 1, gapMs);
        gapsMs.push_back(gapMs * SlowTimes);
        colours += std::string(SlowHits, 'd');
        gapsMs.insert(gapsMs.end(), SlowHits - 1, gapMs * SlowTimes);
        return {"Taiko", Gapped(colours, gapsMs)};
    }

    // A chart measured with a mash window: `MashedMs` covers the gap of the fast notes, as the judgement windows
    // of a real chart do at this speed.
    constexpr double MashedMs = FastGapMs / 2.0;
    struct Mashed
    {
        OneHandParameters parameters;
        OneHandResult result;
        ReadingResult reading;
        Tempo tempo;
        std::vector<StyleResult> styles;

        explicit Mashed(const ChartInput &chart, double mashWindowMs = MashedMs, const StyleParameters &style = {})
        {
            parameters.mashWindowMs = mashWindowMs;
            const ReadingParameters readingParameters;
            result = MeasureOneHand(chart, parameters);
            reading = MeasureReading(result.notes, readingParameters);
            tempo = ReadTempo(result.notes, style.tempo, readingParameters.sameGapRatio);
            styles = MeasureStyles({result.notes, reading, tempo, parameters, style});
        }
    };

    template <typename Measured> const StyleResult &StyleOf(const Measured &measured, std::string_view name)
    {
        for (const auto &style : measured.styles)
        {
            if (style.name == name)
                return style;
        }
        throw std::runtime_error("No such way of playing.");
    }

    // The framed pattern's hits as the strokes cut them: a slash before every stroke but the first.
    std::string CutOf(const Mashed &measured, std::string_view style, std::size_t count)
    {
        const auto &notes = StyleOf(measured, style).notes;
        std::string text;
        for (std::size_t index = SlowHits; index < SlowHits + count; ++index)
        {
            if (index > SlowHits && !notes[index].isStrokeSecond)
                text += '/';
            text += measured.result.notes[index].finger == IndexFinger ? 'd' : 'k';
        }
        return text;
    }

    std::vector<HandMotion> Singles(std::string_view colours, double gapMs)
    {
        std::vector<HandMotion> motions;
        for (std::size_t index = 0; index < colours.size(); ++index)
            motions.push_back({.time = FromMs(gapMs * static_cast<double>(index)),
                               .finger = colours[index] == 'd' ? IndexFinger : MiddleFinger});
        return motions;
    }

    // A stick, or one finger for both keys: no slide and no trill, a change of colour is a heavier jack.
    void AStickTakesAnotherColourAsAHeavierJack()
    {
        OneHandParameters sticks;
        sticks.changeFactor = 1.1;
        const std::string trill = "dkdkdkdkdkdkdkdkdkdk", jack(trill.size(), 'd');
        const auto changing = MeasureMotions(Singles(trill, SlotMs), sticks);
        const auto same = MeasureMotions(Singles(jack, SlotMs), sticks);
        const auto keys = MeasureMotions(Singles(trill, SlotMs), OneHandParameters{});
        for (std::size_t index = 1; index < trill.size(); ++index)
        {
            Check(changing[index] > same[index] * 1.1 - 1e-9, "Every change of colour is heavier than the jack by the factor or more.");
            Check(keys[index] < same[index], "With two fingers the same notes are a trill, lighter than the jack.");
        }
        const auto sameOnKeys = MeasureMotions(Singles(jack, SlotMs), OneHandParameters{});
        CheckNear(same.back(), sameOnKeys.back(), 1e-12, "One colour is the same jack with a stick and with a finger");
        CheckNear(MotionSpeed(Singles("dk", SlotMs)[0], Singles("dk", SlotMs)[1], SlotMs, sticks), 250.0 * 1.1, 1e-9,
                  "The speed of a change at BPM 250");
        CheckNear(ReturnSpeed(Singles("dk", SlotMs)[0], Singles("dk", SlotMs)[1], SlotMs * 2.0, sticks), 0.0, 0.0,
                  "No finger returns: nothing is trilled");

        const MeasuredChart measured({"Taiko", Pattern("dkkd", 20, 60.0)});
        const auto &stick = StyleOf(measured, "마이바찌부분양타"), &finger = StyleOf(measured, "부분양타");
        for (std::size_t index = 0; index < stick.notes.size(); ++index)
            Check(stick.notes[index].hand == finger.notes[index].hand, "The hands are those of the way with keys.");
        Check(stick.peakPhysical > finger.peakPhysical, "The same hands are heavier without slides and trills.");
    }

    // A double stroke is as heavy as one hit at twice the level BPM, and heavier by as much as it reaches less.
    void ADoubleStrokeWeighsByTheSpeedItReaches()
    {
        const MeasuredChart measured({"Taiko", Gapped("ddkdk", {FastGapMs})});
        const auto &hits = measured.result.notes;
        const DoubleStrokeParameters numbers;
        OneHandParameters exact, covered, half;
        covered.mashWindowMs = FastGapMs / 2.0;
        half.mashWindowMs = FastGapMs / 4.0;
        const auto weight = [&hits, &numbers](std::size_t first, const OneHandParameters &oneHand) {
            return *MotionOf(hits, {.first = first, .count = 2}, {oneHand, numbers}).strokeWeight;
        };
        CheckNear(weight(0, exact), 500.0 / 360.0, 1e-12, "One colour, hit apart: 360");
        CheckNear(weight(0, covered), 1.0, 1e-12, "One colour, both keys at once: 500, as one hit");
        CheckNear(weight(0, half), 500.0 / 430.0, 1e-12, "Half of the gap covered: midway");
        CheckNear(weight(1, covered), 500.0 / 360.0, 1e-12, "Don then kat: 360 whatever the window");
        CheckNear(weight(2, covered), 500.0 / 480.0, 1e-12, "Kat then don: 480");
        const auto same = MotionOf(hits, {.first = 0, .count = 2}, {exact, numbers});
        const auto mixed = MotionOf(hits, {.first = 1, .count = 2}, {exact, numbers});
        Check(same.finger == IndexFinger && !mixed.finger, "A stroke of one colour has its key, a mixed one none.");
        const auto one = MotionOf(hits, {.first = 2, .count = 1}, {exact, numbers});
        Check(one.finger == MiddleFinger && !one.strokeWeight, "One hit is no double stroke.");

        // Kinds of motion after each other, 100 ms apart: BPM 300 as a jack.
        const HandMotion don{.time = FromMs(0.0), .finger = IndexFinger};
        const HandMotion katRoll{.time = FromMs(100.0), .finger = MiddleFinger, .strokeWeight = 1.25};
        const HandMotion donRoll{.time = FromMs(100.0), .finger = IndexFinger, .strokeWeight = 1.25};
        const HandMotion mixedRoll{.time = FromMs(100.0), .strokeWeight = 1.5};
        CheckNear(MotionSpeed(don, donRoll, 100.0, exact), 300.0 * 1.25, 1e-9, "A double stroke: the jack times its weight");
        CheckNear(MotionSpeed(don, katRoll, 100.0, exact), 300.0 * 1.25 * 1.1, 1e-9, "Of the other colour: the change too");
        CheckNear(MotionSpeed(don, mixedRoll, 100.0, exact), 300.0 * 1.5, 1e-9, "A mixed one changes nothing");
        const HandMotion katAfter{.time = FromMs(200.0), .finger = MiddleFinger};
        CheckNear(MotionSpeed(donRoll, katAfter, 100.0, exact), 300.0 * 1.1, 1e-9, "One hit after a double stroke changes so too");
        CheckNear(ReturnSpeed(donRoll, katAfter, 200.0, exact), 0.0, 0.0, "And is no trill.");
        exact.doubleStrokeChangeFactor = 1.3;
        CheckNear(MotionSpeed(don, katRoll, 100.0, exact), 300.0 * 1.25 * 1.3, 1e-9, "The change factor is a number of its own");
    }

    // The hands take the strokes in turn. The cut has as many double strokes of one colour as it can, and of such
    // cuts it is the one that loads the hands least.
    void FastNotesAreCutIntoStrokes()
    {
        const std::string_view even = "dddddddddddddddd", named = "kdkdddkdkdddkdddd", pairs = "ddkkddkkddkkddkk";
        const Mashed evenChart(Framed(even, FastGapMs)), namedChart(Framed(named, FastGapMs));
        const Mashed pairChart(Framed(pairs, FastGapMs));
        Check(CutOf(evenChart, "롤처리", even.size()) == "dd/dd/dd/dd/dd/dd/dd/dd",
              "One colour: two at a time: " + CutOf(evenChart, "롤처리", even.size()));
        // Double strokes of one colour come first: as many of them as the pattern holds, and around them whatever
        // is lightest. The last kat-don stroke takes a don off four, but it repeats the strokes before it.
        Check(CutOf(namedChart, "롤처리", named.size()) == "kd/kd/dd/kd/kd/dd/kd/dd/d",
              "Kat-don strokes all the way, the hands going on as they were: " +
                  CutOf(namedChart, "롤처리", named.size()));
        Check(CutOf(namedChart, "마이바찌롤처리", named.size()) == "kd/kd/dd/kd/kd/dd/kd/dd/d", "With sticks too.");
        const std::string_view tail = "kdddd";
        const Mashed tailChart(Framed(tail, FastGapMs));
        Check(CutOf(tailChart, "롤처리", tail.size()) == "k/dd/dd",
              "With nothing to repeat the four dons are two strokes: " + CutOf(tailChart, "롤처리", tail.size()));
        const std::string_view threes = "kddkddkddkddk";
        const Mashed threeChart(Framed(threes, FastGapMs));
        Check(CutOf(threeChart, "롤처리", threes.size()) == "k/dd/k/dd/k/dd/k/dd/k",
              "The dons two at a time and the kats alone, not strokes over both colours: " +
                  CutOf(threeChart, "롤처리", threes.size()));
        Check(CutOf(threeChart, "마이바찌롤처리", threes.size()) == "k/dd/k/dd/k/dd/k/dd/k", "With sticks too.");
        Check(CutOf(pairChart, "롤처리", pairs.size()) == "dd/kk/dd/kk/dd/kk/dd/kk",
              "Pairs of one colour: a stroke each: " + CutOf(pairChart, "롤처리", pairs.size()));
        // Without a mash window the two hits of a stroke must be hit apart and one hit a hand would be lighter
        // here, but double strokes of one colour come before the load.
        const Mashed exactChart(Framed(pairs, FastGapMs), 0.0);
        Check(CutOf(exactChart, "롤처리", pairs.size()) == "dd/kk/dd/kk/dd/kk/dd/kk",
              "Strokes of one colour whatever they cost: " + CutOf(exactChart, "롤처리", pairs.size()));
        Check(CutOf(pairChart, "완전양타", pairs.size()) == "d/d/k/k/d/d/k/k/d/d/k/k/d/d/k/k", "No other way of playing has double strokes.");

        const auto &rolled = StyleOf(evenChart, "롤처리").notes;
        for (std::size_t index = SlowHits; index < SlowHits + even.size(); ++index)
        {
            const std::size_t stroke = (index - SlowHits) / 2;
            Check(rolled[index].hand == static_cast<int>((SlowHits + stroke) % HandCount), "The hands take the strokes in turn.");
            Check(rolled[index].startHand == MainHand && rolled[index].finger == IndexFinger, "Keys by colour, from the main hand.");
            Check(rolled[index].handLevel == rolled[SlowHits + stroke * 2].handLevel, "Both hits of a stroke have its level.");
        }
        for (std::size_t index = 0; index < SlowHits; ++index)
            Check(!rolled[index].isStrokeSecond, "Slow notes are one hit a stroke: only fast notes are taken two at a time.");

        // Both hands in turn, 16 hits: with double strokes a hand moves half as often.
        const auto &alternated = StyleOf(evenChart, "완전양타");
        Check(StyleOf(evenChart, "롤처리").peakPhysical < alternated.peakPhysical * 0.75,
              "Double strokes are much lighter on a fast run of one colour.");
        Check(StyleOf(evenChart, "마이바찌롤처리").peakPhysical > StyleOf(evenChart, "롤처리").peakPhysical,
              "With sticks a double stroke reaches less.");
    }

    // A stream of double strokes at BPM X is the level of a jack at X / 2 (500 when both keys go down at once), and
    // 500 / 360 times that when the two hits must be hit apart.
    void AStreamOfDoubleStrokesIsMeasuredByItsBpm()
    {
        // Hit 200 starts the main hand's 51st stroke: the levels are compared there, away from the stream's end.
        constexpr std::size_t Hits = 400, MidHit = 200, MidStroke = MidHit / 4;
        const ChartInput chart{"Taiko", Gapped(std::string(Hits, 'd'), {FastGapMs})};
        OneHandParameters exact, covered;
        covered.mashWindowMs = FastGapMs / 2.0;
        const ReadingParameters reading;
        const StyleParameters style;
        const auto *rolls = FindPlayStyle("롤처리");
        const auto levelWith = [&](const OneHandParameters &oneHand) {
            const auto measured = MeasureOneHand(chart, oneHand);
            const auto read = MeasureReading(measured.notes, reading);
            const auto tempo = ReadTempo(measured.notes, style.tempo, reading.sameGapRatio);
            const auto result = MeasureStyle({measured.notes, read, tempo, oneHand, style}, *rolls);
            for (std::size_t index = 0; index <= MidHit; ++index)
                Check(result.notes[index].isStrokeSecond == (index % 2 == 1), std::format("Two at a time through the stream: hit {}", index));
            return result.notes[MidHit].handLevel;
        };
        // The main hand's strokes come every four hits: a jack of 100 strokes at that gap.
        const auto jack = MeasureMotions(Singles(std::string(Hits / 4, 'd'), FastGapMs * 4.0), exact);
        const auto apart = MeasureMotions(Singles(std::string(Hits / 4, 'd'), FastGapMs * 4.0 * 360.0 / 500.0), exact);
        CheckNear(levelWith(exact), apart[MidStroke], apart[MidStroke] * 1e-9, "Hit apart: the jack 500 / 360 times as fast");
        Check(apart[MidStroke] > jack[MidStroke] * 1.3, "Much heavier than the jack of the hand's gap.");

        // The numbers as they are named: 200 strokes a hand at 16th notes of BPM 360 are level 250 when hit
        // apart, and so are 200 at BPM 500 when both keys go down at once.
        const auto streamLevel = [](double bpm, double weight) {
            std::vector<HandMotion> strokes;
            for (std::size_t stroke = 0; stroke < LevelHits; ++stroke)
                strokes.push_back({.time = FromMs(60000.0 / bpm * static_cast<double>(stroke)),
                                   .finger = IndexFinger,
                                   .strokeWeight = weight});
            return MeasureMotions(strokes, OneHandParameters{}).back();
        };
        CheckNear(streamLevel(360.0, 500.0 / 360.0), LevelBpm, 0.01, "BPM 360 hit apart");
        CheckNear(streamLevel(500.0, 1.0), LevelBpm, 0.01, "BPM 500 at once");
        CheckNear(streamLevel(480.0, 500.0 / 480.0), LevelBpm, 0.01, "BPM 480 kat-don");
        CheckNear(streamLevel(320.0, 500.0 / 320.0), LevelBpm, 0.01, "BPM 320 with sticks, both colours");
        const auto mashed = MeasureMotions(Singles(std::string(Hits / 4, 'd'), FastGapMs * 4.0), covered);
        CheckNear(levelWith(covered), mashed[MidStroke], mashed[MidStroke] * 1e-9, "Both keys at once: the jack of the hand's gap");
    }

    // A stroke of another size than the one before it in the same fast notes is harder to read.
    void UnevenStrokesAreHarderToRead()
    {
        const std::string_view threes = "dddkdddkdddkdddk";
        StyleParameters heavy;
        heavy.unevenStrokeReadingWeight = 3.0;
        const Mashed measured(Framed(threes, FastGapMs)), weighted(Framed(threes, FastGapMs), MashedMs, heavy);
        const auto cut = CutOf(measured, "롤처리", threes.size());
        Check(cut == "d/dd/kd/dd/kd/dd/kd/dd/k", "Kat-don strokes again, with one hit left at either end: " + cut);
        const auto &notes = StyleOf(measured, "롤처리").notes, &heavier = StyleOf(weighted, "롤처리").notes;
        // The second stroke is two hits after one, the last one hit after two.
        const std::string_view uneven = "0110000000000001";
        for (std::size_t index = 0; index < threes.size(); ++index)
        {
            const auto &note = notes[SlowHits + index];
            Check(note.isUnevenStroke == (uneven[index] == '1'), std::format("Hit {} of the pattern", index));
            const double hand = note.isOffHandRead ? StyleParameters{}.offHandReadingWeight : 1.0;
            const double size = note.isUnevenStroke ? 2.0 : 1.0;
            CheckNear(note.readingSpeed, measured.reading.notes[SlowHits + index].speed * hand * size, 1e-9,
                      "The reading speed with both weights");
            if (note.isUnevenStroke)
                CheckNear(heavier[SlowHits + index].readingSpeed, note.readingSpeed * 1.5, 1e-9, "The weight is a number");
        }
        Check(!notes[SlowHits - 1].isUnevenStroke && !notes[SlowHits + threes.size()].isUnevenStroke,
              "Strokes outside the fast notes are not compared.");
        for (const auto &style : measured.styles)
        {
            if (FindPlayStyle(style.name)->doubleStrokes)
                continue;
            for (const auto &note : style.notes)
                Check(!note.isUnevenStroke && !note.isStrokeSecond, "Only double strokes have strokes to be uneven.");
        }
    }

    // 롤처리 is 부분양타 played in strokes: the hands take the strokes in turn up to the beat gap of a player of double
    // strokes (twice the beat gap), the main hand starts anew after a longer gap, and a hit that stands alone is the
    // main hand's.
    void DoubleStrokesStartAnewAfterALongGap()
    {
        constexpr std::size_t First = 6, Second = 4;
        // Fast notes of 40 ms have a beat gap of 80 ms: 320 ms is longer than two of them, 160 ms (with the
        // same-gap range) is not.
        const double longMs = FastGapMs * 8.0, beatsMs = FastGapMs * SlowTimes;
        std::vector<double> gapsMs(SlowHits, longMs);
        gapsMs.insert(gapsMs.end(), First - 1, FastGapMs);
        gapsMs.push_back(longMs);
        gapsMs.insert(gapsMs.end(), Second - 1, FastGapMs);
        gapsMs.push_back(beatsMs);
        gapsMs.insert(gapsMs.end(), Second - 1, FastGapMs);
        gapsMs.insert(gapsMs.end(), SlowHits, longMs);
        const Mashed measured({"Taiko", Gapped(std::string(gapsMs.size() + 1, 'd'), gapsMs)});
        const auto handsOf = [&](std::string_view style) {
            std::string hands;
            for (const auto &note : StyleOf(measured, style).notes)
                hands += note.hand == MainHand ? 'R' : 'L';
            return hands;
        };
        Check(handsOf("롤처리") == "RRRRRRRR" "RRLLRR" "RRLL" "RRLL" "RRRRRRRR",
              "Three strokes, two from the main hand again, and two more in turn across two beat gaps: " + handsOf("롤처리"));
        Check(handsOf("부분양타") == "RRRRRRRR" "RLRLRL" "RLRL" "RLRL" "RRRRRRRR",
              "부분양타 starts anew after one beat gap: " + handsOf("부분양타"));
        Check(handsOf("완전양타") == "RLRLRLRL" "RLRLRL" "RLRL" "RLRL" "RLRLRLRL", "완전양타 never starts anew: " + handsOf("완전양타"));
        Check(TraitsOf(*FindPlayStyle("롤처리")).turns.name == "stroke_beat", "Double strokes take turns up to their own beat gap.");
        Check(TraitsOf(*FindPlayStyle("마이바찌롤처리")).turns.name == "stroke_beat", "With sticks too.");
    }

    // Pairs of notes far closer than the notes around them (20 ms, then 80 ms to the next): the tempo reads the
    // pairs as the fast notes, and a player of double strokes takes each as one note and all of them in turn.
    void PairsCountAsOneNoteAndAreTakenInTurn()
    {
        constexpr std::size_t Groups = 40;
        constexpr double pairMs = 20.0, betweenMs = 80.0;
        std::vector<double> gapsMs;
        for (std::size_t group = 0; group < Groups; ++group)
            gapsMs.insert(gapsMs.end(), {pairMs, betweenMs, betweenMs});
        const Mashed measured({"Taiko", Gapped(std::string(gapsMs.size() + 1, 'd'), gapsMs)}, pairMs);
        const auto &notes = StyleOf(measured, "롤처리").notes;
        // dd d dd d ...: the pair with the main hand, the single hit with the off hand.
        std::size_t wrong = 0;
        for (std::size_t index = 0; index + 1 < notes.size(); ++index)
        {
            const std::size_t inGroup = index % 3;
            const int expected = inGroup < 2 ? MainHand : OffHand;
            wrong += notes[index].hand == expected && notes[index].isStrokeSecond == (inGroup == 1) ? 0 : 1;
        }
        Check(wrong == 0, std::format("dd d dd d is right right, left, right right, left: {} of {} hits differ", wrong, notes.size()));
        Check(StyleOf(measured, "롤처리").peakPhysical < StyleOf(measured, "부분양타").peakPhysical,
              "And that is lighter than a hand for each note of a pair.");
    }

    // Double strokes take the fast notes two at a time; they are not buzzed on top of that.
    void DoubleStrokesAreNotBuzzed()
    {
        const ChartInput chart{"Taiko", Pattern("dddddddddddddddd    ", 6, FastGapMs / 2.0)};
        OneHandParameters oneHand;
        oneHand.mashWindowMs = 32.0;
        const ReadingParameters reading;
        const StyleParameters style;
        const auto measured = MeasureOneHand(chart, oneHand);
        const auto read = MeasureReading(measured.notes, reading);
        const auto tempo = ReadTempo(measured.notes, style.tempo, reading.sameGapRatio);
        const BuzzWindow buzz{.widthMs = 48.0, .restMs = 90.0, .fromHits = 0.0, .fullHits = 1.0};
        Check(PlanBuzzes(measured.notes, tempo, buzz).buzzes, "The runs can be buzzed.");
        const StyleInput plain{measured.notes, read, tempo, oneHand, style};
        const StyleInput buzzed{measured.notes, read, tempo, oneHand, style, buzz};
        for (const auto &way : PlayStyles())
        {
            const auto without = MeasureStyle(plain, way), with = MeasureStyle(buzzed, way);
            const bool same = without.peakPhysical == with.peakPhysical;
            Check(same == way.doubleStrokes, std::format("{}: buzzing changes every way but double strokes", way.name));
        }
    }

    // What the player plays with settles which ways of playing count.
    void AnAssumptionHoldsItsWaysOfPlaying()
    {
        const std::array<std::size_t, Assumptions.size()> expected{18, 19, 6, 7};
        for (std::size_t index = 0; index < Assumptions.size(); ++index)
        {
            std::size_t held = 0;
            for (const auto &style : PlayStyles())
                held += Holds(Assumptions[index], style) ? 1 : 0;
            Check(held == expected[index], std::format("{} holds {} ways, expected {}", Assumptions[index].key, held, expected[index]));
        }
        Check(Holds(Assumptions[0], *FindPlayStyle("완전양타")) && !Holds(Assumptions[0], *FindPlayStyle("롤처리")),
              "Keys without double strokes: what was measured before them.");
        Check(Holds(Assumptions[1], *FindPlayStyle("롤처리")) && !Holds(Assumptions[1], *FindPlayStyle("마이바찌롤처리")),
              "Double strokes on keys.");
        Check(Holds(Assumptions[2], *FindPlayStyle("마이바찌부분양타")) && !Holds(Assumptions[2], *FindPlayStyle("부분양타")),
              "Sticks never count the ways with keys.");
        Check(Holds(Assumptions[3], *FindPlayStyle("마이바찌롤처리")), "Sticks with double strokes.");

        // A fast run of one colour: double strokes are the easiest where they are assumed, and only there.
        const ParameterFile file;
        const JudgementWindows windows{.greatMs = 32.0, .okMs = 74.0};
        const auto run = Framed("dddddddddddddddddddddddddddddddd", 50.0);
        const auto goals = MeasureGoals({run, windows, file}).goals.withBuzz;
        Check(goals.size() == PlayStyles().size(), "Every way of playing has its goals.");
        const auto *keys = EasiestStyle(goals, Assumptions[0]), *rolled = EasiestStyle(goals, Assumptions[1]);
        const auto *sticks = EasiestStyle(goals, Assumptions[2]), *stickRolled = EasiestStyle(goals, Assumptions[3]);
        Check(keys != nullptr && rolled != nullptr, "Each has an easiest way.");
        Check(sticks != nullptr && stickRolled != nullptr, "With sticks too.");
        Check(rolled->skills[StarGoal] <= keys->skills[StarGoal], "More ways to choose from never make it harder.");
        Check(stickRolled->skills[StarGoal] <= sticks->skills[StarGoal], "With sticks too.");
        Check(FindPlayStyle(keys->name)->sticks == false && !FindPlayStyle(keys->name)->doubleStrokes, "Keys: a way with keys.");
        Check(FindPlayStyle(sticks->name)->sticks, "Sticks: a way with sticks.");
        for (const auto &goal : goals)
        {
            const auto *style = FindPlayStyle(goal.name);
            if (Holds(Assumptions[3], *style))
                Check(stickRolled->skills[StarGoal] <= goal.skills[StarGoal], "The easiest of those the assumption holds.");
        }
        Check(EasiestStyle({}, Assumptions[0]) == nullptr, "Without ways of playing there is no easiest one.");
    }

    void StrokeNumbersAreReadFromTheFile()
    {
        std::istringstream text("stick_change_factor = 1.2\ndouble_stroke_change_factor = 1.3\n"
                                "double_stroke_same_exact_bpm = 300\ndouble_stroke_same_mashed_bpm = 520\n"
                                "double_stroke_kat_don_bpm = 450\ndouble_stroke_don_kat_bpm = 340\n"
                                "stick_double_stroke_same_exact_bpm = 380\nstick_double_stroke_same_mashed_bpm = 390\n"
                                "stick_double_stroke_kat_don_bpm = 310\nstick_double_stroke_don_kat_bpm = 305\n"
                                "double_stroke_uneven_reading = 2.5\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "Every name is known.");
        CheckNear(file.style.stickChangeFactor, 1.2, 1e-12, "stick_change_factor");
        CheckNear(file.parameters.doubleStrokeChangeFactor, 1.3, 1e-12, "double_stroke_change_factor");
        CheckNear(file.style.doubleStrokes.sameExactBpm, 300.0, 1e-12, "double_stroke_same_exact_bpm");
        CheckNear(file.style.doubleStrokes.sameMashedBpm, 520.0, 1e-12, "double_stroke_same_mashed_bpm");
        CheckNear(file.style.doubleStrokes.katDonBpm, 450.0, 1e-12, "double_stroke_kat_don_bpm");
        CheckNear(file.style.doubleStrokes.donKatBpm, 340.0, 1e-12, "double_stroke_don_kat_bpm");
        CheckNear(file.style.stickDoubleStrokes.sameExactBpm, 380.0, 1e-12, "stick_double_stroke_same_exact_bpm");
        CheckNear(file.style.stickDoubleStrokes.sameMashedBpm, 390.0, 1e-12, "stick_double_stroke_same_mashed_bpm");
        CheckNear(file.style.stickDoubleStrokes.katDonBpm, 310.0, 1e-12, "stick_double_stroke_kat_don_bpm");
        CheckNear(file.style.stickDoubleStrokes.donKatBpm, 305.0, 1e-12, "stick_double_stroke_don_kat_bpm");
        CheckNear(file.style.unevenStrokeReadingWeight, 2.5, 1e-12, "double_stroke_uneven_reading");

        const ParameterFile defaults;
        CheckNear(defaults.style.stickChangeFactor, 1.1, 1e-12, "The stick's change");
        CheckNear(defaults.parameters.doubleStrokeChangeFactor, 1.1, 1e-12, "The double stroke's change: the same number, kept apart");
        CheckNear(defaults.style.doubleStrokes.sameMashedBpm, 500.0, 1e-12, "Keys, both at once");
        CheckNear(defaults.style.stickDoubleStrokes.sameExactBpm, 400.0, 1e-12, "Sticks, one colour");
        CheckNear(defaults.style.stickDoubleStrokes.sameMashedBpm, 400.0, 1e-12, "A stick presses nothing at once");
        CheckNear(defaults.style.stickDoubleStrokes.donKatBpm, 320.0, 1e-12, "Sticks, both colours");
        std::string listed;
        for (const auto &value : NamedValues(defaults))
            listed += std::format("{}={};", value.name, value.text);
        Check(listed.find("stick_change_factor=1.1;double_stroke_uneven_reading=2;double_stroke_same_exact_bpm=360;") !=
                  std::string::npos,
              "The settings list the new names: " + listed);
        Check(listed.find("stick_double_stroke_kat_don_bpm=320;stick_double_stroke_don_kat_bpm=320;") != std::string::npos,
              "And those of the sticks.");

        std::istringstream bad("double_stroke_don_kat_bpm = 0\n");
        const auto fallen = ReadParameters(bad);
        Check(!fallen.problems.empty(), "A speed of nothing cannot be used.");
        CheckNear(fallen.style.doubleStrokes.donKatBpm, 360.0, 1e-12, "And the defaults are used");
        std::istringstream worse("double_stroke_change_factor = 0\n");
        Check(!ReadParameters(worse).problems.empty(), "Nor a change that takes nothing.");
    }

    // Cutting looks at each hit a fixed number of times: twenty times the hits take about twenty times as long.
    void CuttingALongChartTakesTimeByItsLength()
    {
        const auto cutMs = [](std::size_t hits) {
            const ChartInput chart{"Taiko", Pattern("ddkdkkdkdddkkdkd", hits / 16, FastGapMs)};
            const OneHandParameters oneHand;
            const auto measured = MeasureOneHand(chart, oneHand);
            const auto tempo = ReadTempo(measured.notes, TempoParameters{}, ReadingParameters{}.sameGapRatio);
            const DoubleStrokeParameters numbers;
            const auto start = std::chrono::steady_clock::now();
            const std::vector<HitRange> whole{{.first = 0, .count = measured.notes.size()}};
            const auto strokes = CutStrokes(measured.notes, tempo, whole, {oneHand, numbers});
            const std::chrono::duration<double, std::milli> taken = std::chrono::steady_clock::now() - start;
            std::size_t covered = 0;
            for (std::size_t index = 0; index < strokes.size(); ++index)
            {
                const auto &stroke = strokes[index].hits;
                Check(stroke.first == covered && stroke.count >= 1 && stroke.count <= 2, "The strokes cover the hits in order.");
                Check(strokes[index].hand == static_cast<int>(index % HandCount), "One stretch: the hands take the strokes in turn.");
                covered += stroke.count;
            }
            Check(covered == measured.notes.size(), "Every hit is in a stroke.");
            return taken.count();
        };
        const double shortMs = cutMs(4000), longMs = cutMs(80000);
        Check(longMs < std::max(shortMs, 1.0) * 100.0, std::format("4000 hits {:.1f} ms, 80000 hits {:.1f} ms", shortMs, longMs));
        const OneHandParameters oneHand;
        const DoubleStrokeParameters numbers;
        Check(CutStrokes({}, Tempo{}, {}, {oneHand, numbers}).empty(), "No hits, no strokes.");
        // Outside the stretches every hit is a stroke of the main hand, and every stretch starts with the main hand.
        const ChartInput chart{"Taiko", Pattern("dddddddd", 1, FastGapMs)};
        const auto measured = MeasureOneHand(chart, oneHand);
        const auto tempo = ReadTempo(measured.notes, TempoParameters{}, ReadingParameters{}.sameGapRatio);
        const std::vector<HitRange> two{{.first = 1, .count = 3}, {.first = 5, .count = 2}};
        const auto parted = CutStrokes(measured.notes, tempo, two, {oneHand, numbers});
        std::string hands;
        for (const auto &stroke : parted)
            hands += std::string(stroke.hits.count, stroke.hand == MainHand ? 'R' : 'L') + "/";
        Check(hands.starts_with("R/") && hands.ends_with("/R/") && parted[1].hand == MainHand, "Parts: " + hands);
        std::size_t afterFirst = 0;
        while (parted[afterFirst].hits.first < two[1].first)
            ++afterFirst;
        Check(parted[afterFirst].hits.first == two[1].first && parted[afterFirst].hand == MainHand,
              "The second stretch starts anew with the main hand: " + hands);
    }
} // namespace

TestList StrokeTests()
{
    return {
        {"AStickTakesAnotherColourAsAHeavierJack", AStickTakesAnotherColourAsAHeavierJack},
        {"ADoubleStrokeWeighsByTheSpeedItReaches", ADoubleStrokeWeighsByTheSpeedItReaches},
        {"FastNotesAreCutIntoStrokes", FastNotesAreCutIntoStrokes},
        {"AStreamOfDoubleStrokesIsMeasuredByItsBpm", AStreamOfDoubleStrokesIsMeasuredByItsBpm},
        {"UnevenStrokesAreHarderToRead", UnevenStrokesAreHarderToRead},
        {"DoubleStrokesStartAnewAfterALongGap", DoubleStrokesStartAnewAfterALongGap},
        {"PairsCountAsOneNoteAndAreTakenInTurn", PairsCountAsOneNoteAndAreTakenInTurn},
        {"DoubleStrokesAreNotBuzzed", DoubleStrokesAreNotBuzzed},
        {"AnAssumptionHoldsItsWaysOfPlaying", AnAssumptionHoldsItsWaysOfPlaying},
        {"StrokeNumbersAreReadFromTheFile", StrokeNumbersAreReadFromTheFile},
        {"CuttingALongChartTakesTimeByItsLength", CuttingALongChartTakesTimeByItsLength},
    };
}
