#include "OsuChartReader.h"
#include "TextFields.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace rhythm_difficulty
{
    namespace
    {
        constexpr int WhistleSound = 2, FinishSound = 4, ClapSound = 8;
        constexpr int CircleType = 1, SliderType = 2, SpinnerType = 8;

        // A judgement window in ms as two lines over the OverallDifficulty that meet at MiddleDifficulty.
        struct WindowLines
        {
            double atZero{};
            double perPointBelowMiddle{};
            double perPointAboveMiddle{};
        };
        constexpr double LowestDifficulty = 0.0, MiddleDifficulty = 5.0, HighestDifficulty = 10.0;
        constexpr WindowLines GreatWindow{50.0, 3.0, 3.0};
        constexpr WindowLines OkWindow{120.0, 8.0, 6.0};

        double WindowMs(const WindowLines &lines, double difficulty)
        {
            const double below = std::min(difficulty, MiddleDifficulty);
            const double above = std::max(difficulty - MiddleDifficulty, 0.0);
            return lines.atZero - lines.perPointBelowMiddle * below - lines.perPointAboveMiddle * above;
        }

        struct TimingPoint
        {
            double time{};
            double beatLength{};
            bool uninherited{true};
        };

        std::vector<std::string_view> Split(std::string_view line)
        {
            std::vector<std::string_view> fields;
            for (std::size_t start = 0;;)
            {
                const auto comma = line.find(',', start);
                fields.push_back(Trim(line.substr(start, comma == std::string_view::npos ? comma : comma - start)));
                if (comma == std::string_view::npos)
                    return fields;
                start = comma + 1;
            }
        }

        Microseconds FromMilliseconds(double milliseconds)
        {
            return Microseconds(std::llround(milliseconds * 1000.0));
        }

        // Beat length (ms) and slider velocity at `time`: an uninherited point sets the beat and resets the
        // velocity to 1, an inherited point after it sets the velocity (-100 / beat length, 0.1 to 10).
        // Empty when no point is uninherited.
        std::optional<std::pair<double, double>> BeatAndVelocityAt(const std::vector<TimingPoint> &points, double time)
        {
            const auto firstBeat = std::ranges::find_if(points, &TimingPoint::uninherited);
            if (firstBeat == points.end())
                return std::nullopt;
            double beat = firstBeat->beatLength, velocity = 1;
            for (const auto &point : points)
            {
                if (point.time > time)
                    break;
                if (point.uninherited)
                {
                    beat = point.beatLength;
                    velocity = 1;
                }
                else if (point.beatLength < 0)
                    velocity = std::clamp(-100.0 / point.beatLength, 0.1, 10.0);
            }
            return std::pair{beat, velocity};
        }

        constexpr int TaikoMode = 1;
        constexpr std::size_t HitFields = 5, SpinnerFields = 6, SliderFields = 8, TimingFields = 2;
        constexpr std::size_t UninheritedField = 6;

        struct Reader
        {
            OsuChart chart;
            std::string section;
            std::size_t lineNumber{};
            std::optional<int> mode;
            double sliderMultiplier{1.4};
            std::optional<double> overallDifficulty;
            std::vector<TimingPoint> timing;
            std::vector<std::vector<std::string>> hitObjects;
            std::vector<std::size_t> hitObjectLines;
            // The first thing that could not be read. Once it is set the chart is not used.
            std::optional<std::string> problem;

            void Fail(std::string message)
            {
                if (!problem)
                    problem = std::move(message);
            }

            void FailAt(std::size_t line, std::string_view what)
            {
                Fail(std::format("Line {}: {}.", line, what));
            }

            // Empty, and a problem, when `text` is not a number.
            std::optional<double> Number(std::string_view text, std::size_t line)
            {
                const auto number = ParseNumber(text);
                if (!number)
                    FailAt(line, std::format("'{}' is not a number", text));
                return number;
            }

            void Line(std::string_view line)
            {
                line = Trim(line);
                if (line.empty() || line.starts_with("//"))
                    return;
                if (line.front() == '[' && line.back() == ']')
                {
                    section = std::string(line.substr(1, line.size() - 2));
                    return;
                }
                if (section == "TimingPoints")
                    return TimingLine(line);
                if (section == "HitObjects")
                {
                    std::vector<std::string> fields;
                    for (const auto field : Split(line))
                        fields.emplace_back(field);
                    hitObjects.push_back(std::move(fields));
                    hitObjectLines.push_back(lineNumber);
                    return;
                }
                const auto colon = line.find(':');
                if (colon == std::string_view::npos)
                    return;
                Setting(Trim(line.substr(0, colon)), Trim(line.substr(colon + 1)));
            }

            void Setting(std::string_view key, std::string_view value)
            {
                if (section == "Metadata" && key == "Title")
                    chart.title = std::string(value);
                else if (section == "Metadata" && key == "Version")
                    chart.version = std::string(value);
                else if (section == "General" && key == "Mode")
                    mode = static_cast<int>(Number(value, lineNumber).value_or(0.0));
                else if (section == "Difficulty" && key == "SliderMultiplier")
                    sliderMultiplier = Number(value, lineNumber).value_or(sliderMultiplier);
                else if (section == "Difficulty" && key == "OverallDifficulty")
                    overallDifficulty = Number(value, lineNumber);
            }

            void TimingLine(std::string_view line)
            {
                const auto fields = Split(line);
                if (fields.size() < TimingFields)
                    return FailAt(lineNumber, "incomplete timing point");
                const auto time = Number(fields[0], lineNumber), beatLength = Number(fields[1], lineNumber);
                if (!time || !beatLength)
                    return;
                TimingPoint point{*time, *beatLength};
                if (fields.size() > UninheritedField)
                    point.uninherited = Number(fields[UninheritedField], lineNumber).value_or(1.0) != 0;
                timing.push_back(point);
            }

            // The end of the slider that starts at `time`. Empty, and a problem, when it cannot be read.
            std::optional<Microseconds> SliderEnd(const std::vector<std::string> &fields, std::size_t line, double time)
            {
                if (fields.size() < SliderFields)
                {
                    FailAt(line, "incomplete slider");
                    return std::nullopt;
                }
                const auto slides = Number(fields[6], line), length = Number(fields[7], line);
                if (!slides || !length)
                    return std::nullopt;
                const auto beatAndVelocity = BeatAndVelocityAt(timing, time);
                if (!beatAndVelocity)
                {
                    Fail("The chart has no uninherited timing point.");
                    return std::nullopt;
                }
                const auto [beat, velocity] = *beatAndVelocity;
                return FromMilliseconds(time + *length * *slides / (sliderMultiplier * 100.0 * velocity) * beat);
            }

            // The end of the spinner. Empty, and a problem, when it cannot be read.
            std::optional<Microseconds> SpinnerEnd(const std::vector<std::string> &fields, std::size_t line)
            {
                if (fields.size() < SpinnerFields)
                {
                    FailAt(line, "incomplete spinner");
                    return std::nullopt;
                }
                const auto end = Number(fields[5], line);
                if (!end)
                    return std::nullopt;
                return FromMilliseconds(*end);
            }

            // Empty, and a problem, when the hit object cannot be read.
            std::optional<ChartNote> HitObject(const std::vector<std::string> &fields, std::size_t line)
            {
                if (fields.size() < HitFields)
                {
                    FailAt(line, "incomplete hit object");
                    return std::nullopt;
                }
                const auto time = Number(fields[2], line), typeNumber = Number(fields[3], line),
                           soundNumber = Number(fields[4], line);
                if (!time || !typeNumber || !soundNumber)
                    return std::nullopt;
                const auto type = static_cast<int>(*typeNumber), sound = static_cast<int>(*soundNumber);
                const bool kat = (sound & (WhistleSound | ClapSound)) != 0;
                const bool big = (sound & FinishSound) != 0;
                ChartNote note{FromMilliseconds(*time)};
                if ((type & SliderType) != 0)
                {
                    note.keyType = big ? taiko_key::BigRoll : taiko_key::Roll;
                    note.end = SliderEnd(fields, line, *time);
                    return note.end ? std::optional{note} : std::nullopt;
                }
                if ((type & SpinnerType) != 0)
                {
                    note.keyType = taiko_key::Balloon;
                    note.end = SpinnerEnd(fields, line);
                    return note.end ? std::optional{note} : std::nullopt;
                }
                if ((type & CircleType) == 0)
                {
                    FailAt(line, "unknown hit object type");
                    return std::nullopt;
                }
                note.keyType = big ? (kat ? taiko_key::BigKat : taiko_key::BigDon) : (kat ? taiko_key::Kat : taiko_key::Don);
                return note;
            }

            OsuChartRead Finish()
            {
                if (mode != TaikoMode)
                    Fail("Only native osu!taiko charts (Mode: 1) are supported.");
                if (sliderMultiplier <= 0.0)
                    Fail("SliderMultiplier must be above 0.");
                std::ranges::stable_sort(timing, {}, &TimingPoint::time);
                chart.input.mode = "Taiko";
                if (overallDifficulty)
                {
                    chart.overallDifficulty = *overallDifficulty;
                    chart.windows = OsuTaikoWindows(*overallDifficulty);
                }
                for (std::size_t index = 0; index < hitObjects.size() && !problem; ++index)
                {
                    if (const auto note = HitObject(hitObjects[index], hitObjectLines[index]))
                        chart.input.notes.push_back(*note);
                }
                if (problem)
                    return {.chart = std::nullopt, .problem = std::move(*problem)};
                std::ranges::stable_sort(chart.input.notes, {}, &ChartNote::time);
                return {.chart = std::move(chart), .problem = {}};
            }
        };
    } // namespace

    JudgementWindows OsuTaikoWindows(double overallDifficulty)
    {
        const double difficulty = std::clamp(overallDifficulty, LowestDifficulty, HighestDifficulty);
        return {.greatMs = WindowMs(GreatWindow, difficulty), .okMs = WindowMs(OkWindow, difficulty)};
    }

    OsuChartRead ReadOsuChart(std::istream &text)
    {
        Reader reader;
        std::string line;
        while (std::getline(text, line))
        {
            ++reader.lineNumber;
            // A UTF-8 byte order mark may start the file.
            if (reader.lineNumber == 1 && line.starts_with("\xEF\xBB\xBF"))
                line.erase(0, 3);
            reader.Line(line);
        }
        return reader.Finish();
    }

    OsuChartRead ReadOsuChart(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return {.chart = std::nullopt, .problem = "The chart file could not be opened."};
        return ReadOsuChart(file);
    }
} // namespace rhythm_difficulty
