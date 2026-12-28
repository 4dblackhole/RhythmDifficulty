#pragma once

namespace rhythm_difficulty
{
    // The level shown for a difficulty (급). It has the shape of osu!'s star rating: scale * ln(1 + difficulty / bend),
    // so a difficulty of 0 is level 0 and the higher the difficulty, the closer one more level is to the difficulty
    // times a fixed number. The curve is named by two difficulties and the levels they have.
    struct LevelParameters
    {
        double lowDifficulty{166.0};
        double lowLevel{50.0};
        double highDifficulty{250.0};
        double highLevel{70.0};
    };

    // False when no such curve goes through both: the two must rise, and the higher one must have fewer levels for
    // its difficulty than the lower one (the curve bends down).
    [[nodiscard]] bool AreUsable(const LevelParameters &parameters);

    struct LevelScale
    {
        double scale{};
        double bend{};

        // Infinite for an infinite difficulty (a goal that is not reached).
        [[nodiscard]] double LevelOf(double difficulty) const;
    };

    // False when a number would divide by zero or the curve would not rise.
    [[nodiscard]] bool AreUsable(const LevelScale &scale);

    // The curve of the star-like value: a chart's full-combo difficulty as a number close to its osu!taiko star
    // rating. The two numbers are the ones closest to the star ratings of the 71 charts they were fitted on.
    inline constexpr LevelScale DefaultStarScale{.scale = 5.16, .bend = 109.0};

    // The curve through both points. `parameters` must be usable.
    [[nodiscard]] LevelScale ScaleFor(const LevelParameters &parameters);
} // namespace rhythm_difficulty
