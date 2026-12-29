#pragma once
#include "DoubleStrokes.h"
#include "HandLevels.h"
#include "OneHandDifficulty.h"
#include "PlayStyle.h"
#include "MonoBuzz.h"
#include "ReadingDifficulty.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace rhythm_difficulty
{
    // The numbers that turn a way of playing's hands into its difficulty.
    struct StyleParameters
    {
        TempoParameters tempo;
        // A reading point that is hit with the other hand than the way of playing starts with weighs this many
        // times its reading speed, and so do the hits read with it.
        double offHandReadingWeight{2.0};
        // The reading value of a hit is its reading speed averaged over this long before and after it: reads that
        // come close together are read ahead in the time around them. 0 keeps the speed of the hit's own group.
        double readingWindowMs{400.0};
        // A hand's physical line is drawn between two of its hits when they are no farther apart than this; over a
        // longer rest the hand has no value.
        double handRestMs{1000.0};
        // The difficulty of a hit, from its physical value p and its reading value r:
        // (p'^joinPower + r^joinPower)^(1 / joinPower), p' = physicalBase * (p / physicalBase)^physicalPower.
        // `physicalBase` is the physical value that keeps its number: over it a fast hand counts for more than its
        // speed, under it for less. With 150, 2 and 3 this is cbrt((p * p / 150)^3 + r^3); a physical power of 1
        // leaves the physical value as it is. The larger the join power, the less the smaller of the two adds: 1 is
        // their sum, 2 the root of the squares, a very large one the larger of the two. With 3 an ordinary reading
        // adds little where the physical side is high, and a reading above the physical side stays whole.
        double physicalBase{150.0};
        double physicalPower{2.0};
        double joinPower{3.0};
        // A hand with a drum stick, or with one finger for both of its keys (PlayStyle::sticks): a note of another
        // colour than the hand's previous note takes the jack of its gap times this.
        double stickChangeFactor{1.1};
        // Double strokes on keys, and with sticks: a stick cannot press two keys at once, so the mash window
        // makes no difference there, and the order of the two colours makes none either.
        DoubleStrokeParameters doubleStrokes;
        DoubleStrokeParameters stickDoubleStrokes{
            .sameExactBpm = 400.0, .sameMashedBpm = 400.0, .katDonBpm = 320.0, .donKatBpm = 320.0};
        // A chart cut into double strokes is harder to read where the strokes are not all of one size: a stroke
        // of another size than the stroke before it in the same fast notes weighs this many times its reading
        // speed.
        double unevenStrokeReadingWeight{2.0};
    };

    // False when a number would divide by zero or a root would be taken of less than nothing.
    [[nodiscard]] bool AreUsable(const StyleParameters &parameters);

    // What one way of playing asks for at one hit.
    struct StyleNote
    {
        // The hand and finger that take the hit, and the hand the way of playing would start with there.
        int hand{};
        int finger{};
        int startHand{};
        // The level of the hit's own hand there: that hand's hits measured the way one hand playing only them is.
        // The off hand's level is divided by OneHandParameters::offHandFactor, since it is that much slower.
        double handLevel{};
        // Each hand's physical line at the time of the hit. At a hit of the other hand it is read off between the
        // hand's hits on either side; 0 where the hand rests longer than StyleParameters::handRestMs.
        std::array<double, HandCount> handLevels{};
        // The physical value: the larger of the two hands' lines.
        double physical{};
        // True when the reading point this hit is read with is hit with the other hand than the start hand.
        bool isOffHandRead{};
        // True for the second hit of a double stroke: the hand's motion at the hit before it takes this one too.
        bool isStrokeSecond{};
        // True when the hit is in a stroke of another size than the stroke before it in the same fast notes
        // (a way of playing with double strokes only).
        bool isUnevenStroke{};
        // The reading speed of the hit (ReadingNote::speed), times the off-hand weight and the uneven-stroke
        // weight where they apply.
        double readingSpeed{};
        // The reading value: `readingSpeed` averaged over time.
        double reading{};
        // The difficulty: the physical and the reading value put together.
        double difficulty{};
    };

    struct StyleResult
    {
        std::string_view name;
        // One per hit, in the order of the hits.
        std::vector<StyleNote> notes;
        // The highest values of the chart, and the difficulty averaged over the hits.
        double peakPhysical{};
        double peakReading{};
        double peakDifficulty{};
        double meanDifficulty{};
    };

    // What measuring a way of playing needs: the hits of the chart (HitsOf), their reading and their tempo.
    struct StyleInput
    {
        const std::vector<OneHandNote> &hits;
        const ReadingResult &reading;
        const Tempo &tempo;
        const OneHandParameters &oneHand;
        const StyleParameters &parameters;
        // What may be buzzed (not by a way of playing with double strokes, which takes its fast notes two at a
        // time instead). Buzzed hits are one hit to the physical side: the hands are settled and measured on
        // the chart with one hit per motion, and every hit of a motion has the hand and the level of its first.
        // The reading is that of the whole chart.
        BuzzWindow buzz{};
        // When it asks for it the measuring ends early and the results are not complete: MeasureStyles returns
        // fewer of them, and whoever passed the token must look at it before using any.
        std::stop_token stop{};
    };

    // The chart as it is hit when buzzed, the same for every way of playing. Empty but for `buzzes` when nothing is.
    struct BuzzedPlay
    {
        // True when some hits are buzzed.
        bool buzzes{};
        // The first hits of the motions, the hits' places among them, and the tempo they are played at.
        std::vector<OneHandNote> leaders;
        std::vector<std::size_t> places;
        Tempo tempo;
        // For every hit how much of the buzz counts there, 0 to 1.
        std::vector<double> shares;
    };
    // What `input.buzz` lets be buzzed.
    [[nodiscard]] BuzzedPlay PlanBuzzedPlay(const StyleInput &input);

    // One way of playing measured without buzzing, and with it where that is another play.
    struct LooseStyle
    {
        StyleResult plain;
        std::optional<StyleResult> buzzed;
    };
    // `play` must be that of `input`, and `hands` made with the graphs of its one-hand numbers.
    [[nodiscard]] LooseStyle MeasureLoosely(const StyleInput &input, const PlayStyle &style, const BuzzedPlay &play,
                                            HandLevels &hands);

    // The parameters of `input` must be usable.
    [[nodiscard]] StyleResult MeasureStyle(const StyleInput &input, const PlayStyle &style);

    // Every way of playing of PlayStyles(), in that order.
    [[nodiscard]] std::vector<StyleResult> MeasureStyles(const StyleInput &input);

    // The value (StyleNote::physical, reading or difficulty) that `share` of the hits of `result` lie above:
    // 0.5 is the median, 0.01 the level of the hardest hundredth. It is the hit at that rank from the lowest
    // (the share of the count, rounded down); 0 without hits.
    [[nodiscard]] double ValueExceededBy(const StyleResult &result, double StyleNote::*value, double share);

    // The difficulty of one hit from its physical and its reading value.
    [[nodiscard]] double JoinedDifficulty(double physical, double reading, const StyleParameters &parameters);
} // namespace rhythm_difficulty
