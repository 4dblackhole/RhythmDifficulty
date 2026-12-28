#pragma once

namespace rhythm_difficulty
{
    // The longest hit error (ms, early or late) that still earns each judgement in the play that is measured.
    // The mash windows and the width of the mono buzz come from them.
    struct JudgementWindows
    {
        double greatMs{};
        double okMs{};
    };
} // namespace rhythm_difficulty
