#pragma once
#include "DifficultyInput.h"
#include "LoadCurve.h"
#include "OneHandParameters.h"
#include <stop_token>
#include <cstddef>
#include <optional>
#include <vector>

namespace rhythm_difficulty
{
    // The index finger takes don, the middle finger takes kat.
    inline constexpr int IndexFinger = 0;
    inline constexpr int MiddleFinger = 1;
    inline constexpr int OneHandFingerCount = 2;
    // Both hands in turn: the main hand takes the first note.
    inline constexpr int MainHand = 0;
    inline constexpr int OffHand = 1;
    inline constexpr int HandCount = 2;

    // One playable hit and how the model saw it, in three ways of playing. "One hand" plays both colours with one
    // hand; "per colour" gives each colour its own hand; "alternating" gives every note to the other hand than the
    // note before, with no reset, each hand having a don key and a kat key. Each way evens out its own hits inside
    // the mash window first, then works on those times.
    struct OneHandNote
    {
        // Index into ChartInput::notes.
        std::size_t chartIndex{};
        Microseconds time{};
        int finger{};
        // The speeds look at one gap only, as a one-hand 8th-note BPM (30000 / gap in ms), with no memory of
        // earlier notes.
        // One hand. Same colour as the previous note: the gap to it (a jack). Another colour: the larger of the
        // slide (the speed of the gap to the previous note times the slide's share, which lies between
        // exactSlideFactor and slideFactor by the mash window) and the finger's return (the speed
        // of the gap to this finger's own previous hit times trillFactor), so a single change of colour is light
        // and the trill load comes when the first finger hits again. 0 for the first note.
        double oneHandSpeed{};
        // Per colour: the gap to the previous note of the same colour. 0 for a colour's first note.
        double perColourSpeed{};
        // The levels are built on the speeds: the level of the player whose load is exactly at the limit at this
        // note, with the loads of earlier notes as the hits-speed graph and the rests since leave them, and the
        // long fatigue on top. 0 for a first note.
        double level{};
        double perColourLevel{};
        // Alternating: the hand that takes the note, and its speed and level when that hand's notes are measured
        // the way one hand playing only them is, times the stream factor. Both hands count as equally fast.
        // 0 for a hand's first note.
        int alternatingHand{};
        double alternatingSpeed{};
        double alternatingLevel{};
        // One hand: the load after the note for a player of the chart's peak level (1 = the limit).
        double usedAtPeak{};
    };

    struct OneHandResult
    {
        std::vector<OneHandNote> notes;
        // The highest one-hand level, and the first note that has it. Empty when the chart has no playable hit.
        double peakLevel{};
        std::optional<std::size_t> peakNote;
        double perColourPeakLevel{};
        double alternatingPeakLevel{};
    };

    // One motion of a hand: one hit, or a double stroke (롤처리) that takes two neighbouring hits.
    struct HandMotion
    {
        // The time of its first hit.
        Microseconds time{};
        // The key it hits: IndexFinger for don, MiddleFinger for kat. Empty for a double stroke over both colours.
        std::optional<int> finger;
        // Set for a double stroke: it takes this many times the jack of the gap to the hand's motion before it.
        std::optional<double> strokeWeight;

        bool operator==(const HandMotion &) const = default;
    };

    // The share of the gap between two hits that the mash window closes when both move toward each other, 0 to 1.
    [[nodiscard]] double MashedShare(double gapMs, const OneHandParameters &parameters);

    // The speed of `motion` from the hand's motion before it alone, `playedGapMs` after it (the gap as it is
    // played; the gap in the chart is that of the motions' times). The same key: a jack. Another key: the slide,
    // or the jack times the change factor for a hand that cannot slide. Where one of the two is a double stroke:
    // the jack times the stroke's weight, and times the double-stroke change factor from one colour to the other.
    // The return of a finger after a trill is not in it: that looks further back (ReturnSpeed).
    [[nodiscard]] double MotionSpeed(const HandMotion &previous, const HandMotion &motion, double playedGapMs,
                                     const OneHandParameters &parameters);

    // The speed of a finger's return after the other finger of the hand: the jack of the gap since this finger's
    // own previous hit, `sinceOwnMs`, times the trill factor. 0 where the hand does not trill: `motion` hits the
    // same key as `previous`, the hand's motion before it, one of the two is a double stroke, or the hand cannot
    // slide. A motion's speed is the larger of this and MotionSpeed.
    [[nodiscard]] double ReturnSpeed(const HandMotion &previous, const HandMotion &motion, double sinceOwnMs,
                                     const OneHandParameters &parameters);

    // The level at every motion of one hand that plays only them, in their order: the motions are evened out
    // inside the mash window, their speeds are the larger of MotionSpeed and ReturnSpeed, and the loads build up as in
    // MeasureOneHand. 0 for the first motion. `parameters` must be usable.
    // When `stop` asks for it the measuring ends early and the levels are not complete: the caller that passed
    // the token must look at it before using them.
    [[nodiscard]] std::vector<double> MeasureMotions(const std::vector<HandMotion> &motions,
                                                     const OneHandParameters &parameters,
                                                     const std::stop_token &stop = {});
    // The same with the graphs of `parameters` already made, for whoever measures more than one hand.
    [[nodiscard]] std::vector<double> MeasureMotions(const std::vector<HandMotion> &motions,
                                                     const OneHandParameters &parameters, const HandCurves &curves,
                                                     const std::stop_token &stop);

    // Every don and kat of the chart (big ones as one hit), not measured yet. Rolls and balloons are left out.
    [[nodiscard]] std::vector<OneHandNote> HitsOf(const ChartInput &chart);

    // Measures every don and kat (big ones as one hit). Rolls and balloons are left out.
    // `parameters` must be usable (AreUsable).
    // When `stop` asks for it the measuring ends early and the result is not complete.
    [[nodiscard]] OneHandResult MeasureOneHand(const ChartInput &chart, const OneHandParameters &parameters,
                                               const std::stop_token &stop = {});

    // The one-hand 8th-note BPM a player of `level` holds for `hits` even hits of one finger, read from the
    // hits-speed graph. `hits` is 2 or more.
    [[nodiscard]] double HeldSpeed(double level, std::size_t hits, const OneHandParameters &parameters);
} // namespace rhythm_difficulty
