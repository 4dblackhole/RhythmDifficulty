#pragma once
#include <charconv>
#include <optional>
#include <string_view>

namespace rhythm_difficulty
{
    // `text` without the spaces, tabs and carriage returns at its ends.
    [[nodiscard]] inline std::string_view Trim(std::string_view text)
    {
        const auto first = text.find_first_not_of(" \t\r");
        if (first == std::string_view::npos)
            return {};
        const auto last = text.find_last_not_of(" \t\r");
        return text.substr(first, last - first + 1);
    }

    // The number that all of `text` spells; empty when it is not one.
    [[nodiscard]] inline std::optional<double> ParseNumber(std::string_view text)
    {
        double number = 0.0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
            return std::nullopt;
        return number;
    }
} // namespace rhythm_difficulty
