#pragma once
#include <cstddef>
#include <optional>
#include <vector>

namespace rhythm_difficulty
{
    // The level scale: an even jack (one finger) of LevelHits hits at a one-hand 8th-note BPM is that level. The
    // hits-speed graph is written for the player of level LevelBpm.
    inline constexpr double LevelBpm = 250.0;
    inline constexpr std::size_t LevelHits = 200;

    // One point of the hits-speed graph: the player of level LevelBpm holds `bpm` (one-hand 8th-note BPM of one
    // finger) for `hits` even hits.
    struct HeldSpeedPoint
    {
        double hits{};
        double bpm{};
    };

    // One point of the recovery graph: a gap `multiple` times the gap a load was built at takes away `share` of
    // that load at once.
    struct RecoveryPoint
    {
        double multiple{};
        double share{};
    };

    // The numbers and graphs of the one-hand stamina model. A level is a one-hand 8th-note BPM of one finger (a
    // jack) held for LevelHits hits; the speed a player of a level holds for another number of hits is read from
    // the hits-speed graph and is proportional to the level.
    struct OneHandParameters
    {
        // A note loads the hand by its speed to this power: bigger makes a little more speed cost much more, and
        // makes the slower notes between fast ones matter less.
        double speedPower{8.0};
        // The hits-speed graph, by rising hits and falling speed. Between two points the speed changes evenly (in
        // its logarithm, over the logarithm of the gaps played); before the first point it goes on as between the
        // first two, past the last point it stays. Only the shape counts: the speeds are taken relative to the
        // speed at LevelHits.
        std::vector<HeldSpeedPoint> heldSpeed{{2.0, 437.0},   {3.0, 373.0},   {5.0, 330.0},   {9.0, 300.0},
                                              {17.0, 281.0},  {30.0, 270.0},  {100.0, 255.0}, {200.0, 250.0},
                                              {500.0, 246.0}, {1000.0, 244.0}, {2000.0, 243.0}};
        // The recovery graph, by rising multiple. A gap no longer than the load's own gap takes nothing; between
        // two points the share left changes evenly (in its logarithm), and past the last point it goes on as
        // between the last two.
        std::vector<RecoveryPoint> recovery{{1.25, 0.01}, {1.5, 0.1},  {1.67, 0.2}, {1.85, 0.35},
                                            {2.0, 0.5},   {3.0, 0.77}, {4.0, 0.9},  {5.0, 0.96}};
        // The long fatigue: what a hit still loads the hand with once it is this many of its own gaps old. Rests
        // do not take it away; it only goes as the hit grows older, the way the hits-speed graph flattens. Next
        // to the load of the younger hits it never counts as more than it does in an endless even jack, so a
        // burst after a rest is harder than a fresh one while slow notes stay easy.
        double longFatigueHits{100.0};
        // A finger alternating with the other finger of the hand reaches its solo speed divided by this.
        double trillFactor{1.3};
        // One hand, a note whose colour differs from the previous note's: rolling onto the other finger takes this
        // share of what the same gap would take as a jack. It is small but not 0, because the roll must be on time.
        double slideFactor{1.0 / 3.0};
        // The same share when the roll must land exactly on its note. The slide factor is what it takes once the
        // mash window lets the two notes of the roll meet (each moves by the window, so twice the window covers
        // their gap in the chart); with a narrower window the share lies evenly between the two. It starts
        // equal to the slide factor: then the window makes no difference to a roll.
        double exactSlideFactor{slideFactor};
        // Set for a hand that cannot slide or trill between its two keys (a drum stick, or one finger for both
        // keys): a note of another colour than the hand's previous note takes the jack of its gap times this.
        std::optional<double> changeFactor;
        // A double stroke, or the motion after one, of another colour than the hand's motion before it: a hand
        // that plays double strokes cannot slide or trill there either, and the motion takes the jack of its gap
        // times this.
        double doubleStrokeChangeFactor{1.1};
        // How far a hit may move from its note time to even out the rhythm, in milliseconds. 0 keeps the chart's rhythm.
        double mashWindowMs{0.0};
        // Both hands in turn: a hand inside a stream is this many times harder than the same hand playing its
        // notes alone. 1 leaves it as it is: a stream is held as long as the off hand holds its half.
        double streamFactor{1.0};
        // The off hand reaches this share of the main hand's speed at every number of hits. 1 makes the hands equal.
        // Without special training the off hand is usually 5 to 10 % slower. The one-hand and alternating graphs
        // do not use it; it is for the notes the off hand gets once a way of playing has settled the hands.
        double offHandFactor{0.925};
    };

    // False when a number would divide by zero or make a load grow in a rest.
    [[nodiscard]] bool AreUsable(const OneHandParameters &parameters);

    // The share of a load that a gap `multiple` times the load's own gap takes away at once, read from the
    // recovery graph. `parameters` must be usable.
    [[nodiscard]] double RecoveredShare(double multiple, const OneHandParameters &parameters);

    // The speed held for `hits` even hits of one finger, as a multiple of the speed held for LevelHits hits, read
    // from the hits-speed graph. `hits` is more than 1 and need not be whole. `parameters` must be usable.
    [[nodiscard]] double HeldRatio(double hits, const OneHandParameters &parameters);
} // namespace rhythm_difficulty
