#pragma once
#include "OneHandDifficulty.h"
#include "ReadingDifficulty.h"
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace rhythm_difficulty
{
    // How the tempo around a note is read. Fast notes (연타) are the notes closer together than the beat gap
    // (단타 gap) there: the gap of an 8th note when the fast notes are 16th notes. Every way of playing reads the
    // tempo this way.
    struct TempoParameters
    {
        // The beat gap is this many times the fast gap around the note ...
        double beatTimes{2.0};
        // ... "around the note" being the notes this long before and after it ...
        double windowMs{4000.0};
        // ... and the fast gap the shortest gap that makes up at least this share of the gaps there (gaps that are
        // the same gap count together; when no gap comes that often, the gap that comes most).
        double commonShare{0.2};
        // The beat gap is never longer than the gap of an 8th note at this BPM.
        double slowestBeatBpm{180.0};
        // A player of double strokes (롤처리) takes two fast notes as one, so what is read as the fast notes above
        // are that player's 32nd notes, not 16th notes: such a player's hands take turns up to this many times the
        // beat gap.
        double strokeBeatTimes{2.0};
    };

    // False when a number would divide by zero or name no time.
    [[nodiscard]] bool AreUsable(const TempoParameters &parameters);

    // The tempo of a chart, read once for every way of playing.
    struct Tempo
    {
        // The gap before every hit in ms. The first hit has none; its entry is 0 and is not read.
        std::vector<double> gapsMs;
        // The beat gap at every hit.
        std::vector<double> beatGapsMs;
        // Two gaps are the same gap when the longer is at most this many times the shorter.
        double sameGapRatio{};
        // The fast notes: stretches of two or more hits, each closer to the hit before it than the beat gap there.
        // A gap that is the same gap as the beat gap is the beat gap, so "closer" is under beat gap / sameGapRatio.
        std::vector<HitRange> fastRuns;
        // Stretches of two or more hits, each no farther from the hit before it than the beat gap there
        // (up to beat gap * sameGapRatio).
        std::vector<HitRange> beatRuns;
        // The same with TempoParameters::strokeBeatTimes beat gaps: where a player of double strokes takes turns.
        std::vector<HitRange> strokeBeatRuns;
    };

    // `parameters` must be usable and `sameGapRatio` at least 1 (ReadingParameters::sameGapRatio).
    [[nodiscard]] Tempo ReadTempo(const std::vector<OneHandNote> &hits, const TempoParameters &parameters,
                                  double sameGapRatio);

    // Which hand and finger take every hit, one entry per hit.
    struct HandPlan
    {
        // MainHand (right) or OffHand (left).
        std::vector<int> hands;
        // IndexFinger or MiddleFinger: the key of the hand that is hit.
        std::vector<int> fingers;
        // The hand the way of playing would take the hit with if it started anew there. A hit taken with the other
        // hand than this is an off-hand hit: the player arrived there on the wrong hand.
        std::vector<int> startHands;
    };

    // Writes how the hits of `run` (one colour, inside fast notes) are played into `plan`.
    using RollRule = void (*)(HandPlan &plan, const HitRange &run);
    // The stretches of hits a way of playing takes as one: played with both hands in turn, or rolled, from the
    // stretch's first hit on. The next stretch starts anew.
    using Stretches = std::vector<HitRange> (*)(const Tempo &tempo);

    // A way of playing (타법): which hand takes which note. It is made of a few choices, so a new one is a new row
    // of the list in PlayStyle.cpp.
    struct PlayStyle
    {
        std::string_view name;
        // True when each colour has its own hand (don the main hand, kat the off hand); false when the main hand
        // takes both colours.
        bool handsByColour{};
        // True when every hand has one key per colour (the finger follows the colour); false when a hand hits its
        // colour with the index finger and uses the middle finger only to roll.
        bool fingersByColour{true};
        // How a run of one colour inside fast notes is rolled. Null when it is not.
        RollRule roll{};
        // The stretches of fast notes a roll stays inside: the fast notes while they keep one gap (1, a player
        // who starts the roll anew where the gap changes) or all of them (2). Set whenever `roll` is.
        Stretches rollStretches{};
        // Where both hands take turns. Null when they never do.
        Stretches turns{};
        // True when such a stretch starts with the off hand (이복역단), false when it starts with the hand the note
        // has without taking turns.
        bool turnsStartOffHand{};
        // True when each hand holds a drum stick, or has one finger for both of its keys (마이바찌, 2핑거): the hand
        // cannot slide or trill from one colour to the other (StyleParameters::stickChangeFactor).
        bool sticks{};
        // True when a hand may take two neighbouring fast notes with one motion, a double stroke (롤처리). The
        // motions go to the hands in turn where the way of playing takes turns (`turns`, which must be set), each
        // stretch from the main hand on, so which hand takes a hit depends on how the stretch is cut into strokes:
        // MeasureStyle settles that (CutStrokes), and AssignHands gives the hands of one hit per motion.
        bool doubleStrokes{};
        // True when the off hand counts as fast as the main hand: its level is not divided by the off-hand factor
        // (OneHandParameters::offHandFactor). 완전양타, where the hands share every note alike.
        bool evenHands{};
    };

    // One of the choices a way of playing is made of: its name in the JSON and its title in the report.
    struct StyleChoice
    {
        std::string_view name;
        std::string_view title;
    };

    // The choices of a way of playing by name, for listing what kinds there are.
    struct StyleTraits
    {
        // Who takes a note that is not played in turn: the main hand, or each colour its own hand.
        StyleChoice hands;
        // The keys of a hand: one per colour, or one key with the second finger used only to roll.
        StyleChoice fingers;
        // What rolls a run of one colour inside fast notes, and the stretches a roll stays inside.
        StyleChoice roll;
        StyleChoice rollRange;
        // Where both hands take turns, and the hand such a stretch starts with.
        StyleChoice turns;
        StyleChoice turnStart;
        // What a hand plays with: two keys under two fingers, or a stick (one finger) for both colours.
        StyleChoice tool;
        // What one motion of a hand takes: one hit, or up to two.
        StyleChoice strokes;
        // The off hand's physical value: slower than the main hand's by the off-hand factor, or the same.
        StyleChoice offHand;
    };
    [[nodiscard]] StyleTraits TraitsOf(const PlayStyle &style);

    // Every way of playing the tool measures, in the order they are shown.
    [[nodiscard]] std::span<const PlayStyle> PlayStyles();

    // What the player is taken to play with: a chart's own value is that of the easiest way of playing among those
    // the assumption holds. Sticks (or one finger a hand) and keys never mix, and double strokes are a skill a
    // player has or has not, so the ways of playing that use them count only when it is assumed.
    struct Assumption
    {
        // The name in the JSON, and the titles in the report and on the console.
        std::string_view key;
        std::string_view title;
        std::string_view consoleTitle;
        bool sticks{};
        bool doubleStrokes{};
    };
    inline constexpr std::array Assumptions{
        Assumption{"keyboard", "키보드", "keyboard"},
        Assumption{"keyboard_double_strokes", "키보드 + 롤처리", "keyboard + double strokes", false, true},
        Assumption{"sticks", "마이바찌", "sticks", true, false},
        Assumption{"sticks_double_strokes", "마이바찌 + 롤처리", "sticks + double strokes", true, true},
    };
    // True when `style` is one of the ways of playing `assumption` holds.
    [[nodiscard]] bool Holds(const Assumption &assumption, const PlayStyle &style);
    // Null when no way of playing has the name.
    [[nodiscard]] const PlayStyle *FindPlayStyle(std::string_view name);

    // `tempo` must be the tempo of `hits`.
    [[nodiscard]] HandPlan AssignHands(const std::vector<OneHandNote> &hits, const Tempo &tempo,
                                       const PlayStyle &style);
} // namespace rhythm_difficulty
