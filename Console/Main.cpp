#include "ChartMeasure.h"
#include "OneHandDifficulty.h"
#include "OsuChartReader.h"
#include "ParameterFile.h"
#include "ReadingDifficulty.h"
#include "ReportWriter.h"
#include "StyleDifficulty.h"
#include "Version.h"
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

using namespace rhythm_difficulty;

namespace
{
    constexpr int UsageExit = 2, FailureExit = 1;
    constexpr std::wstring_view ParameterFileName = L"params.ini";
    constexpr std::wstring_view DefaultOutputFolder = L"out";
    // From bin\x64\Release up to the folder that holds params.ini.
    constexpr int FoldersFromExeToRoot = 3;

    struct Arguments
    {
        std::filesystem::path chart;
        std::optional<std::filesystem::path> parameters;
        std::filesystem::path output{DefaultOutputFolder};
    };

    std::string Utf8(const std::wstring &text)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
                                             nullptr, nullptr);
        std::string utf8(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), size, nullptr,
                            nullptr);
        return utf8;
    }

    void PrintUsage()
    {
        std::fputs("RhythmDifficulty.Console <chart.osu> [--params <params.ini>] [--out <folder>]\n", stderr);
    }

    // Empty when the arguments name no chart or an option has no value.
    std::optional<Arguments> Parse(int count, wchar_t **values)
    {
        Arguments arguments;
        for (int index = 1; index < count; ++index)
        {
            const std::wstring_view value = values[index];
            const bool isOption = value == L"--params" || value == L"--out";
            if (!isOption)
            {
                arguments.chart = value;
                continue;
            }
            if (index + 1 >= count)
                return std::nullopt;
            if (value == L"--params")
                arguments.parameters = values[++index];
            else
                arguments.output = values[++index];
        }
        if (arguments.chart.empty())
            return std::nullopt;
        return arguments;
    }

    std::filesystem::path ExeFolder()
    {
        std::array<wchar_t, MAX_PATH> path{};
        const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        return std::filesystem::path(std::wstring(path.data(), length)).parent_path();
    }

    // The named file, else params.ini in the current folder, beside the exe, or in the project root.
    std::optional<std::filesystem::path> ParameterPath(const Arguments &arguments)
    {
        if (arguments.parameters)
            return arguments.parameters;
        auto root = ExeFolder();
        for (int level = 0; level < FoldersFromExeToRoot; ++level)
            root = root.parent_path();
        const std::array candidates{std::filesystem::path(ParameterFileName), ExeFolder() / ParameterFileName,
                                    root / ParameterFileName};
        std::error_code ignored;
        for (const auto &candidate : candidates)
        {
            if (std::filesystem::exists(candidate, ignored))
                return candidate;
        }
        return std::nullopt;
    }

    // A missing or unreadable file is one problem and the defaults.
    ParameterFile ReadParameterFile(const std::filesystem::path &path)
    {
        std::ifstream text(path);
        if (text)
            return ReadParameters(text);
        ParameterFile defaults;
        defaults.problems.emplace_back("The parameter file could not be opened; the defaults are used.");
        return defaults;
    }

    ParameterFile LoadParameters(const Arguments &arguments)
    {
        const auto path = ParameterPath(arguments);
        if (!path)
        {
            std::puts("params: defaults");
            return {};
        }
        auto file = ReadParameterFile(*path);
        std::puts(std::format("params: {}", Utf8(path->wstring())).c_str());
        for (const auto &problem : file.problems)
            std::fputs((problem + "\n").c_str(), stderr);
        return file;
    }

    // The goals of every way of playing and the easiest way of each assumption; `kind` follows each line's name.
    void PrintGoals(std::span<const StyleGoals> goals, const ParameterFile &file, std::string_view kind)
    {
        const auto levels = ScaleFor(file.level);
        for (const auto &style : goals)
        {
            // Each goal: its level, then the skill it is the level of, the mash, and the physical and reading values.
            auto line = std::format("{} goals{}:", style.name, kind);
            for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                line += std::format(" {} {:.0f} ({:.0f}, {}{}, physical {:.0f}, reading {:.0f})", Goals[goal].consoleTitle,
                                    levels.LevelOf(style.skills[goal]), style.skills[goal],
                                    MashJudgements[style.mashes[goal]].name, style.buzzes[goal] ? "+buzz" : "",
                                    style.physicals[goal], style.readings[goal]);
            std::puts(line.c_str());
        }
        for (const auto &assumption : Assumptions)
        {
            const auto *easiest = EasiestStyle(goals, assumption);
            if (easiest == nullptr)
                continue;
            std::puts(std::format("easiest full combo{} ({}): {} {:.0f}, level {:.0f}, star-like {:.2f}", kind,
                                  assumption.consoleTitle, easiest->name, easiest->skills[StarGoal],
                                  levels.LevelOf(easiest->skills[StarGoal]),
                                  file.stars.LevelOf(easiest->skills[StarGoal]))
                          .c_str());
        }
    }

    int Run(const Arguments &arguments)
    {
        const auto read = ReadOsuChart(arguments.chart);
        if (!read.chart)
        {
            std::fputs(std::format("{}: {}\n", Utf8(arguments.chart.wstring()), read.problem).c_str(), stderr);
            return FailureExit;
        }
        const auto &chart = *read.chart;
        const auto file = LoadParameters(arguments);
        const auto measure = MeasureChart(chart.input, file, ParametersFor(file, chart.windows),
                                          BuzzFor(file, chart.windows, ParametersFor(file, chart.windows).mashWindowMs));
        const auto &[parameters, result, reading, tempo, buzzes, styles] = measure;
        const auto goals = MeasureGoals({chart.input, chart.windows, file}).goals;

        std::error_code failed;
        std::filesystem::create_directories(arguments.output, failed);
        const auto report = arguments.output / (arguments.chart.stem().wstring() + L".html");
        const auto data = arguments.output / (arguments.chart.stem().wstring() + L".json");
        const ReportInput input{chart.title,  chart.version, chart.input, result,     parameters,
                                reading,      file.reading,  styles,      file.style, chart.overallDifficulty,
                                chart.windows, goals.withBuzz, file.goal, NamedValues(file), file.level, file.stars, buzzes,
                                goals.withoutBuzz};
        if (!WriteReport(report, input) || !WriteStyleData(data, input))
        {
            std::fputs("The report could not be written.\n", stderr);
            return FailureExit;
        }
        for (const auto &style : styles)
        {
            auto line = std::format("{}: physical peak {:.0f}, reading peak {:.0f}", style.name, style.peakPhysical,
                                    style.peakReading);
            for (const auto &value : ListedValues)
            {
                line += std::format("; {}", value.consoleTitle);
                for (const auto &listed : ListedShares)
                    line += std::format(" {} {:.0f}", listed.consoleTitle,
                                        ValueExceededBy(style, value.value, listed.share));
            }
            std::puts(line.c_str());
        }
        PrintGoals(goals.withBuzz, file, "");
        PrintGoals(goals.withoutBuzz, file, " without buzz");
        std::puts(std::format("measured by version {}", MeasureVersion).c_str());
        std::puts(std::format("OD {:.3g}: great {:.3g} ms, ok {:.3g} ms, mash window {:.3g} ms",
                              chart.overallDifficulty, chart.windows.greatMs, chart.windows.okMs,
                              parameters.mashWindowMs)
                      .c_str());
        std::puts(std::format("{} [{}]\nhits {}, one-hand peak level {:.1f}, reads {:.1f} ({:.0f} before repeats), "
                              "reading speed peak {:.0f}\n{}",
                              chart.title, chart.version, result.notes.size(), result.peakLevel, reading.reads,
                              reading.plainReads, reading.peakSpeed, Utf8(report.wstring()))
                      .c_str());
        return 0;
    }
} // namespace

int wmain(int count, wchar_t **values)
{
    SetConsoleOutputCP(CP_UTF8);
    const auto arguments = Parse(count, values);
    if (!arguments)
    {
        PrintUsage();
        return UsageExit;
    }
    return Run(*arguments);
}
