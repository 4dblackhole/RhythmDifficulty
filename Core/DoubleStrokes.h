#pragma once
#include "OneHandDifficulty.h"
#include "PlayStyle.h"
#include <vector>

namespace rhythm_difficulty
{
    // Double strokes (롤처리): a hand takes two neighbouring fast notes with one motion, and the hands take the
    // motions in turn. The numbers say how fast the player of level LevelBpm plays notes that are all taken so, as
    // a 16th-note BPM. At 2 * LevelBpm a hand in such a stream moves as often as in a jack of LevelBpm, so a double
    // stroke that reaches that speed is as heavy as one hit, and one that reaches less is heavier by that much.
    struct DoubleStrokeParameters
    {
        // Both hits of one colour. Exact: the two must be hit apart, on their own times. Mashed: the mash window
        // covers their gap, so both keys can be pressed at once. Between the two by the share of the gap covered.
        double sameExactBpm{360.0};
        double sameMashedBpm{500.0};
        // Kat then don, and don then kat: the order must be kept, so they are never pressed at once.
        double katDonBpm{480.0};
        double donKatBpm{360.0};
    };

    // False when a speed is not above 0.
    [[nodiscard]] bool AreUsable(const DoubleStrokeParameters &parameters);

    // One motion of a hand: one hit or two, and the hand that makes it.
    struct Stroke
    {
        HitRange hits;
        int hand{MainHand};
    };

    // The numbers a chart is cut into strokes with.
    struct StrokeRules
    {
        const OneHandParameters &oneHand;
        const DoubleStrokeParameters &doubleStrokes;
    };

    // The motion of the hits of `stroke` (one hit, or two): a double stroke with its weight.
    [[nodiscard]] HandMotion MotionOf(const std::vector<OneHandNote> &hits, const HitRange &stroke,
                                      const StrokeRules &rules);

    // `hits` cut into strokes, in order: each is one hit, or two neighbouring hits of the same fast notes of
    // `tempo`. In each of `stretches` (in order, not overlapping) the hands take the strokes in turn, the main hand
    // the first, and every stretch is cut on its own. A hit outside them is a stroke of the main hand.
    // A double stroke over both colours is hard to use, so double strokes of one colour come first: of all such
    // cuts those with the most double strokes of one colour are kept. A stroke over both colours that repeats
    // (it holds the same notes as the stroke before it or the one before that, in the same fast notes) counts as
    // the strokes of one colour it takes the place of: the hands may go on with what they were doing, so after
    // kd / dd the notes k d d d d may be kd / dd / d as well as k / dd / dd.
    // Of the cuts that are kept the one that loads the hands least over time is taken: the sum over the strokes of the stroke's speed to the speed power times the time
    // since the same hand's stroke before it. The speed is the larger of MotionSpeed after that stroke and the
    // finger's return (ReturnSpeed, looking one more of the hand's strokes back), over the off-hand factor for
    // the off hand. The mash window does not move the hits
    // here, and the loads do not build up: the cut is settled on the chart's own times, the levels are measured
    // afterwards. `tempo` must be the tempo of `hits`, the stretches lie inside `hits` and the numbers be usable.
    [[nodiscard]] std::vector<Stroke> CutStrokes(const std::vector<OneHandNote> &hits, const Tempo &tempo,
                                                 const std::vector<HitRange> &stretches, const StrokeRules &rules);
} // namespace rhythm_difficulty
