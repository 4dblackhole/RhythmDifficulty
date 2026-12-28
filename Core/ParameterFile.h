#pragma once
#include "GoalDifficulty.h"
#include "LevelScale.h"
#include "OneHandParameters.h"
#include "JudgementWindows.h"
#include "ReadingDifficulty.h"
#include "StyleDifficulty.h"
#include <array>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rhythm_difficulty
{
    // How far the hits of a chart may be mashed, narrowest first: not at all, or within a judgement window.
    // A player who may mash by one of them may also mash by any before it.
    struct MashJudgement
    {
        // The word in the parameter file and in the JSON.
        std::string_view name;
        std::string_view title;
        // Empty: no mashing.
        std::optional<double JudgementWindows::*> window;
    };
    inline constexpr MashJudgement NoMash{"none", "없음", std::nullopt};
    inline constexpr MashJudgement GreatMash{"great", "良", &JudgementWindows::greatMs};
    inline constexpr MashJudgement OkMash{"ok", "可", &JudgementWindows::okMs};
    inline constexpr std::array MashJudgements{NoMash, GreatMash, OkMash};

    // The mash window of `mash` for a chart with these judgement windows; 0 without mashing.
    [[nodiscard]] double MashWindowMs(const MashJudgement &mash, const JudgementWindows &windows);

    // The numbers read from a parameter file, and the lines that could not be used.
    struct ParameterFile
    {
        OneHandParameters parameters;
        ReadingParameters reading;
        StyleParameters style;
        GoalParameters goal;
        LevelParameters level;
        // Mono buzz, in judgement windows: the hits of one motion lie within `width` times the mash window (1 is
        // the length of one side of the window, 2 the whole window, early to late; 0 buzzes nothing), so a run whose
        // hits lie farther apart than that is not buzzed. One and a half: the hand can be tilted or the buzz spread
        // a little, so one motion reaches past one side of the window. A hit after a buzzed run is measured without buzzing
        // when it comes sooner than `rest` times the 可 window after it.
        double buzzWidth{1.5};
        double buzzRest{1.2};
        // How much of the buzz counts by the length of the run (BuzzWindow): `mono_buzz_from_hits`, `mono_buzz_full_hits`,
        // `mono_buzz_mid_hits`, `mono_buzz_spread_hits`.
        double buzzFromHits{BuzzWindow{}.fromHits};
        double buzzFullHits{BuzzWindow{}.fullHits};
        double buzzMidHits{BuzzWindow{}.midHits};
        double buzzSpreadHits{BuzzWindow{}.spreadHits};
        // The curve of the star-like value (`star_scale`, `star_bend`).
        LevelScale stars{DefaultStarScale};
        // The judgement whose window is the mash window of a chart (`mash_judgement`); empty when the file names
        // none, and `mash_window_ms` is used as it is.
        std::optional<double JudgementWindows::*> mashJudgement;
        std::vector<std::string> problems;
    };

    // Lines of `name = number`; `#` starts a comment. Names not in the file keep their defaults.
    // Two names take the points of a graph instead, separated by spaces: `recovery` as `multiple:share` and
    // `held_speed` as `hits:bpm`. The stamina numbers, the reading numbers, the numbers of the ways of playing,
    // the numbers of the goals, the numbers of the levels and the numbers of the star-like value are checked apart: each falls back to its defaults alone.
    // `mash_judgement` takes the name of one of MashJudgements.
    [[nodiscard]] ParameterFile ReadParameters(std::istream &text);

    // False when a chart cannot be measured with the numbers of `file`: one of its groups is not usable. What
    // ReadParameters returns is always usable; numbers set by hand may not be.
    [[nodiscard]] bool AreUsable(const ParameterFile &file);

    // One line of a parameter file, `name = text`.
    struct NamedValue
    {
        std::string_view name;
        std::string text;
        // False for the graphs and for `mash_judgement`.
        bool isNumber{};
    };

    // Every name a parameter file can set, with the value `file` holds, spelled as a parameter file spells it:
    // read back as lines of `name = text` they give the same numbers.
    [[nodiscard]] std::vector<NamedValue> NamedValues(const ParameterFile &file);
    // The same as the text of a parameter file, one `name = text` per line in the order of NamedValues: two files
    // with the same text measure every chart the same, so with MeasureVersion it names what a value was measured by.
    [[nodiscard]] std::string SettingsText(const ParameterFile &file);

    // The numbers to measure a chart with these judgement windows: those of the file, with the window of the
    // file's `mash_judgement` as the mash window when it names one.
    [[nodiscard]] OneHandParameters ParametersFor(const ParameterFile &file, const JudgementWindows &windows);
} // namespace rhythm_difficulty
