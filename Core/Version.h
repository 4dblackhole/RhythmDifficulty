#pragma once
#include <string_view>

namespace rhythm_difficulty
{
    // The version of the rules the values are measured by. It changes whenever a chart could get another value.
    inline constexpr std::string_view MeasureVersion = "1.2";
} // namespace rhythm_difficulty
