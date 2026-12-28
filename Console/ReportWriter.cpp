#include "ReportWriter.h"
#include "NoteTiming.h"
#include "Version.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <string_view>
#include <utility>
#include <vector>

namespace rhythm_difficulty
{
    namespace
    {
        // Whole-chart graph, in its own viewBox units.
        constexpr double OverviewWidth = 1000.0, OverviewHeight = 300.0;
        constexpr double OverviewLeft = 60.0, OverviewRight = 990.0, OverviewTop = 20.0, OverviewBottom = 260.0;
        constexpr double OverviewSecondsPerLabel = 30.0;
        // Close-up, in pixels.
        constexpr double PixelsPerSecond = 160.0;
        constexpr double CloseUpLeft = 60.0, CloseUpRightPadding = 40.0, CloseUpHeight = 730.0;
        constexpr double OneHandTop = 20.0, OneHandBottom = 130.0;
        constexpr double PerColourTop = 160.0, PerColourBottom = 270.0;
        constexpr double LaneY = 305.0, HitRadius = 7.0, BigHitRadius = 11.0;
        // The reads under the notes: a bar as tall as the reads its note asks for, up to one read.
        constexpr double ReadingTop = 340.0, ReadingBottom = 400.0;
        constexpr double LevelTop = 410.0, LevelBottom = 570.0;
        constexpr double TankTop = 600.0, TankBottom = 690.0;
        // Whole-chart speed graph: the graph, then the notes under it on the same time axis.
        constexpr double SpeedOverviewBottom = 220.0, SpeedOverviewLaneY = 244.0, SpeedOverviewHeight = 262.0;
        constexpr double SmallHitRadius = 3.2, SmallBigHitRadius = 5.0;
        // The speed axis ends on the next multiple of this above the largest speed, and has this many grid lines.
        constexpr double SpeedAxisStep = 100.0;
        constexpr int SpeedGridLines = 4;
        // The tank graph shows used stamina up to this much; 1 is an empty tank.
        constexpr double TankShown = 1.5;
        constexpr double BarWidth = 4.0, TapWidth = 16.0;
        // Level grid lines are this far apart, and the axis ends on the next line above the peak.
        constexpr double LevelGridStep = 50.0;
        constexpr double MicrosecondsPerSecond = 1'000'000.0;
        // The level whose held speeds the numbers section lists.
        constexpr double ListedLevel = 250.0;
        constexpr double PercentPerShare = 100.0;
        constexpr std::array<std::size_t, 11> ListedHits{2, 3, 5, 9, 17, 30, 100, 200, 500, 1000, 2000};
        // The periods (in reads) and the numbers of repeats the numbers section lists the share of a read at.
        constexpr std::array<int, 8> ListedPeriods{1, 2, 3, 4, 5, 6, 7, 8};
        constexpr std::array<std::size_t, 8> ListedRepeats{1, 2, 3, 4, 7, 10, 20, 40};

        constexpr std::string_view DonColour = "#f0604e", KatColour = "#4ea8f0", LongColour = "#e8c84a";
        constexpr std::string_view OneHandColour = "#f2f2f2", AlternatingColour = "#5fcf8a";
        constexpr std::string_view ReadingColour = "#e0902c";
        constexpr std::string_view ReadingName = "리딩";
        // What a reading point is called by the kind of its group. A run has no name of its own.
        constexpr std::string_view TurnsName = "동캇", BundleName = "묶어읽기";
        constexpr std::array<std::string_view, OneHandFingerCount> FingerNames{"검지", "중지"};
        // Hands are written R and L (the second hit of a double stroke is r or l: dddddddd is RrLlRrLl).
        constexpr std::array<std::string_view, HandCount> HandNames{"R", "L"};

        constexpr std::string_view Style = R"(
body{font-family:'Malgun Gothic','Segoe UI',sans-serif;margin:16px;background:#15171c;color:#e6e6e6}
h1{font-size:20px;margin:0 0 4px}h2{font-size:16px;margin:22px 0 6px;color:#b9c0cc}
.sum b{font-size:28px;color:#fff}.sum{margin:6px 0}
svg text{fill:#9aa3b2;font-size:11px}
.grid{stroke:#2a2f3a;stroke-width:1}.axis{stroke:#596273;stroke-width:1}
.line{fill:none;stroke-width:1.2;vector-effect:non-scaling-stroke}
.scroll{overflow-x:auto;border:1px solid #2a2f3a;background:#101216}
.n rect.tap{fill:transparent}.n:hover rect.tap{fill:#ffffff14}
#info{min-height:22px;margin:6px 0;color:#fff;font-size:14px}
.key{margin:4px 0;font-size:13px}.key i{display:inline-block;width:18px;height:3px;margin:0 6px 3px 14px;vertical-align:middle}
table{border-collapse:collapse;font-size:13px}td,th{border-bottom:1px solid #2a2f3a;padding:4px 14px 4px 0;text-align:left;white-space:nowrap}
.limit{stroke:#f0604e;stroke-dasharray:4 3;stroke-width:1}
)";

        constexpr std::string_view Script = R"(
const info=document.getElementById('info'),scroll=document.getElementById('scroll');
document.getElementById('closeup').addEventListener('click',e=>{const g=e.target.closest('.n');if(g)info.textContent=g.dataset.i;});
document.getElementById('overview').addEventListener('click',e=>{const r=e.currentTarget.getBoundingClientRect();
const f=((e.clientX-r.left)/r.width*1000-60)/930;scroll.scrollLeft=f*(scroll.scrollWidth-100)-scroll.clientWidth/2+60;});
)";

        double Seconds(Microseconds time)
        {
            return static_cast<double>(time.count()) / MicrosecondsPerSecond;
        }

        std::string Clock(double seconds)
        {
            const double whole = std::floor(seconds / 60.0);
            return std::format("{}:{:06.3f}", static_cast<long long>(whole), seconds - whole * 60.0);
        }

        std::string Escaped(std::string_view text)
        {
            std::string escaped;
            for (const char letter : text)
            {
                if (letter == '&')
                    escaped += "&amp;";
                else if (letter == '<')
                    escaped += "&lt;";
                else if (letter == '>')
                    escaped += "&gt;";
                else if (letter == '"')
                    escaped += "&quot;";
                else
                    escaped += letter;
            }
            return escaped;
        }

        // What the graphs share: the time range and the level axis.
        struct Scale
        {
            double firstSecond{};
            double lastSecond{};
            double topLevel{};
            double topSpeed{};

            double Span() const
            {
                return std::max(lastSecond - firstSecond, 1.0);
            }
        };

        Scale ScaleOf(const ReportInput &input)
        {
            Scale scale;
            if (!input.chart.notes.empty())
            {
                scale.firstSecond = std::floor(Seconds(input.chart.notes.front().time));
                scale.lastSecond = std::ceil(Seconds(input.chart.notes.back().time)) + 1.0;
            }
            const double highestLevel = std::max({input.result.peakLevel, input.result.perColourPeakLevel,
                                                  input.result.alternatingPeakLevel});
            scale.topLevel = std::max(LevelGridStep, std::ceil(highestLevel / LevelGridStep) * LevelGridStep);
            double largestSpeed = 0.0;
            for (const auto &note : input.result.notes)
                largestSpeed = std::max({largestSpeed, note.oneHandSpeed, note.perColourSpeed});
            scale.topSpeed = std::max(SpeedAxisStep, std::ceil(largestSpeed / SpeedAxisStep) * SpeedAxisStep);
            return scale;
        }

        std::string_view ColourOf(int finger)
        {
            return finger == IndexFinger ? DonColour : KatColour;
        }

        bool IsBig(int keyType)
        {
            return keyType == taiko_key::BigDon || keyType == taiko_key::BigKat;
        }

        // The reads a note asks for and the repeat it is part of.
        // The reads hit `index` asks for, and the repeat its group is part of.
        std::string ReadingInfo(std::string_view name, const ReadingResult &reading, std::size_t index)
        {
            const auto &note = reading.notes[index];
            auto text = std::format(" · {} {:.2f}회", name, note.cost);
            const auto &group = reading.tree.groups[note.group];
            if (note.isReadingPoint && group.kind == ReadingKind::Turns)
                text += std::format(" · {}", TurnsName);
            if (note.isReadingPoint && group.kind == ReadingKind::Bundle)
                text += std::format(" · {}", BundleName);
            if (group.repeatPeriod > 0)
                text += std::format(" · 주기 {} 반복 {}회", group.repeatPeriod, group.repeatCount);
            if (note.speed > 0.0)
                text += std::format(" · 속도 {:.0f}", note.speed);
            return text;
        }

        std::string NoteInfo(const ReportInput &input, std::size_t index)
        {
            const auto &note = input.result.notes[index];
            const std::size_t number = index + 1;
            auto text = std::format("#{} · {} · {}", number, Clock(Seconds(note.time)),
                                    FingerNames[static_cast<std::size_t>(note.finger)]);
            text += std::format(" · 원핸드 {:.0f} → {:.0f}급 · 분업 {:.0f} → {:.0f}급 · 피로 {:.2f}", note.oneHandSpeed,
                                note.level, note.perColourSpeed, note.perColourLevel, note.usedAtPeak);
            text += std::format(" · 완전양타 {} {:.0f} → {:.0f}급",
                                HandNames[static_cast<std::size_t>(note.alternatingHand)], note.alternatingSpeed,
                                note.alternatingLevel);
            text += ReadingInfo(ReadingName, input.reading, index);
            return text;
        }

        void AppendOverview(std::string &html, const ReportInput &input, const Scale &scale)
        {
            const auto x = [&scale](double seconds) {
                return OverviewLeft + (OverviewRight - OverviewLeft) * (seconds - scale.firstSecond) / scale.Span();
            };
            const auto y = [&scale](double level) {
                return OverviewBottom - (OverviewBottom - OverviewTop) * level / scale.topLevel;
            };
            html += std::format("<svg id=\"overview\" viewBox=\"0 0 {} {}\" width=\"100%\">", OverviewWidth,
                                OverviewHeight);
            for (double level = 0.0; level <= scale.topLevel; level += LevelGridStep)
            {
                html += std::format("<line class=\"grid\" x1=\"{0}\" x2=\"{1}\" y1=\"{2:.1f}\" y2=\"{2:.1f}\"/>"
                                    "<text x=\"{3}\" y=\"{4:.1f}\" text-anchor=\"end\">{5:.0f}</text>",
                                    OverviewLeft, OverviewRight, y(level), OverviewLeft - 6.0, y(level) + 4.0, level);
            }
            for (double seconds = scale.firstSecond; seconds <= scale.lastSecond; seconds += OverviewSecondsPerLabel)
            {
                html += std::format("<text x=\"{:.1f}\" y=\"{}\" text-anchor=\"middle\">{}:{:02}</text>", x(seconds),
                                    OverviewBottom + 16.0, static_cast<int>(seconds) / 60,
                                    static_cast<int>(seconds) % 60);
            }
            // Per colour first, so the one-hand line lies on top.
            for (int finger = 0; finger < OneHandFingerCount; ++finger)
            {
                html += std::format("<polyline class=\"line\" stroke=\"{}\" points=\"", ColourOf(finger));
                for (const auto &note : input.result.notes)
                {
                    if (note.finger == finger)
                        html += std::format("{:.1f},{:.1f} ", x(Seconds(note.time)), y(note.perColourLevel));
                }
                html += "\"/>";
            }
            for (int hand = 0; hand < HandCount; ++hand)
            {
                html += std::format("<polyline class=\"line\" stroke=\"{}\" points=\"", AlternatingColour);
                for (const auto &note : input.result.notes)
                {
                    if (note.alternatingHand == hand)
                        html += std::format("{:.1f},{:.1f} ", x(Seconds(note.time)), y(note.alternatingLevel));
                }
                html += "\"/>";
            }
            html += std::format("<polyline class=\"line\" stroke=\"{}\" points=\"", OneHandColour);
            for (const auto &note : input.result.notes)
                html += std::format("{:.1f},{:.1f} ", x(Seconds(note.time)), y(note.level));
            html += "\"/>";
            if (input.result.peakNote)
            {
                const auto &peak = input.result.notes[*input.result.peakNote];
                html += std::format("<circle cx=\"{:.1f}\" cy=\"{:.1f}\" r=\"4\" fill=\"{}\"/>", x(Seconds(peak.time)),
                                    y(peak.level), OneHandColour);
            }
            html += "</svg>";
        }

        // Where a graph sits and what its axes span.
        struct Plot
        {
            double left{};
            double pixelsPerSecond{};
            double firstSecond{};
            double top{};
            double bottom{};
            double topValue{};

            double X(double seconds) const
            {
                return left + (seconds - firstSecond) * pixelsPerSecond;
            }

            double Y(double value) const
            {
                return bottom - (bottom - top) * value / topValue;
            }
        };

        struct StepPoint
        {
            double seconds{};
            double value{};
        };

        struct Series
        {
            std::vector<StepPoint> steps;
            std::string_view colour;
        };

        std::vector<Series> OneHandSeries(const OneHandResult &result)
        {
            Series series{.steps = {}, .colour = OneHandColour};
            for (const auto &note : result.notes)
                series.steps.push_back({Seconds(note.time), note.oneHandSpeed});
            return {series};
        }

        std::vector<Series> PerColourSeries(const OneHandResult &result)
        {
            std::vector<Series> all;
            for (int finger = 0; finger < OneHandFingerCount; ++finger)
            {
                Series series{.steps = {}, .colour = ColourOf(finger)};
                for (const auto &note : result.notes)
                {
                    if (note.finger == finger)
                        series.steps.push_back({Seconds(note.time), note.perColourSpeed});
                }
                all.push_back(std::move(series));
            }
            return all;
        }

        // A value belongs to the gap it was worked out from: the line holds a note's value from the previous note
        // of the series up to the note itself, so it falls the moment a burst ends instead of staying high until
        // the next note.
        void AppendSteps(std::string &html, const std::vector<Series> &all, const Plot &plot)
        {
            for (const auto &series : all)
            {
                html += std::format("<polyline class=\"line\" stroke=\"{}\" points=\"", series.colour);
                for (std::size_t index = 1; index < series.steps.size(); ++index)
                {
                    const double y = plot.Y(series.steps[index].value);
                    html += std::format("{:.1f},{:.1f} {:.1f},{:.1f} ", plot.X(series.steps[index - 1].seconds), y,
                                        plot.X(series.steps[index].seconds), y);
                }
                html += "\"/>";
            }
        }

        // A graph over the whole chart with the notes under it: where it sits for values up to `topValue`.
        Plot WholeChartPlot(const Scale &scale, double topValue)
        {
            return {.left = OverviewLeft,
                    .pixelsPerSecond = (OverviewRight - OverviewLeft) / scale.Span(),
                    .firstSecond = scale.firstSecond,
                    .top = OverviewTop,
                    .bottom = SpeedOverviewBottom,
                    .topValue = topValue};
        }

        void AppendValueGrid(std::string &html, const Plot &plot)
        {
            for (int line = 0; line <= SpeedGridLines; ++line)
            {
                const double value = plot.topValue * line / SpeedGridLines;
                html += std::format("<line class=\"grid\" x1=\"{0}\" x2=\"{1}\" y1=\"{2:.1f}\" y2=\"{2:.1f}\"/>"
                                    "<text x=\"{3}\" y=\"{4:.1f}\" text-anchor=\"end\">{5:.0f}</text>",
                                    OverviewLeft, OverviewRight, plot.Y(value), OverviewLeft - 6.0, plot.Y(value) + 4.0,
                                    value);
            }
        }

        void AppendSmallNotes(std::string &html, const ReportInput &input, const Plot &plot)
        {
            for (const auto &note : input.result.notes)
            {
                const bool big = IsBig(input.chart.notes[note.chartIndex].keyType);
                html += std::format("<circle cx=\"{:.1f}\" cy=\"{}\" r=\"{}\" fill=\"{}\"/>",
                                    plot.X(Seconds(note.time)), SpeedOverviewLaneY,
                                    big ? SmallBigHitRadius : SmallHitRadius, ColourOf(note.finger));
            }
        }

        // One speed graph over the whole chart, with the notes under it.
        void AppendSpeedOverview(std::string &html, const ReportInput &input, const Scale &scale,
                                 const std::vector<Series> &all)
        {
            const auto plot = WholeChartPlot(scale, scale.topSpeed);
            html += std::format("<svg viewBox=\"0 0 {} {}\" width=\"100%\">", OverviewWidth, SpeedOverviewHeight);
            AppendValueGrid(html, plot);
            AppendSteps(html, all, plot);
            AppendSmallNotes(html, input, plot);
            html += "</svg>";
        }

        void AppendCloseUpSpeeds(std::string &html, const ReportInput &input, const Scale &scale, double width)
        {
            Plot plot{.left = CloseUpLeft,
                      .pixelsPerSecond = PixelsPerSecond,
                      .firstSecond = scale.firstSecond,
                      .top = OneHandTop,
                      .bottom = OneHandBottom,
                      .topValue = scale.topSpeed};
            AppendSteps(html, OneHandSeries(input.result), plot);
            plot.top = PerColourTop;
            plot.bottom = PerColourBottom;
            AppendSteps(html, PerColourSeries(input.result), plot);
            html += std::format("<text x=\"4\" y=\"{0}\">원핸드</text><text x=\"4\" y=\"{1}\">분업</text>"
                                "<line class=\"axis\" x1=\"{2}\" x2=\"{3:.0f}\" y1=\"{4}\" y2=\"{4}\"/>"
                                "<line class=\"axis\" x1=\"{2}\" x2=\"{3:.0f}\" y1=\"{5}\" y2=\"{5}\"/>",
                                OneHandTop + 10.0, PerColourTop + 10.0, CloseUpLeft, width, OneHandBottom,
                                PerColourBottom);
        }

        void AppendCloseUpFrame(std::string &html, const Scale &scale, double width)
        {
            const auto levelY = [&scale](double level) {
                return LevelBottom - (LevelBottom - LevelTop) * level / scale.topLevel;
            };
            for (double level = 0.0; level <= scale.topLevel; level += LevelGridStep)
            {
                html += std::format("<line class=\"grid\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{2:.1f}\" y2=\"{2:.1f}\"/>",
                                    CloseUpLeft, width, levelY(level));
            }
            for (double seconds = scale.firstSecond; seconds <= scale.lastSecond; seconds += 1.0)
            {
                const double x = CloseUpLeft + (seconds - scale.firstSecond) * PixelsPerSecond;
                html += std::format("<line class=\"grid\" x1=\"{0:.0f}\" x2=\"{0:.0f}\" y1=\"{1}\" y2=\"{2}\"/>"
                                    "<text x=\"{3:.0f}\" y=\"{4}\">{5}:{6:02}</text>",
                                    x, OneHandTop, TankBottom, x + 3.0, CloseUpHeight - 8.0,
                                    static_cast<int>(seconds) / 60, static_cast<int>(seconds) % 60);
            }
            const double limitY = TankBottom - (TankBottom - TankTop) / TankShown;
            html += std::format("<line class=\"axis\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{2}\" y2=\"{2}\"/>"
                                "<line class=\"axis\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{3}\" y2=\"{3}\"/>"
                                "<line class=\"limit\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{4:.1f}\" y2=\"{4:.1f}\"/>",
                                CloseUpLeft, width, LevelBottom, TankBottom, limitY);
        }

        void AppendLongNotes(std::string &html, const ChartInput &chart, const Scale &scale)
        {
            for (const auto &note : chart.notes)
            {
                if (!note.end)
                    continue;
                html += std::format("<line x1=\"{0:.1f}\" x2=\"{1:.1f}\" y1=\"{2}\" y2=\"{2}\" stroke=\"{3}\" "
                                    "stroke-width=\"8\" stroke-linecap=\"round\"/>",
                                    CloseUpLeft + (Seconds(note.time) - scale.firstSecond) * PixelsPerSecond,
                                    CloseUpLeft + (Seconds(*note.end) - scale.firstSecond) * PixelsPerSecond, LaneY,
                                    LongColour);
            }
        }

        void AppendTankLine(std::string &html, const ReportInput &input, const Scale &scale)
        {
            html += std::format("<polyline fill=\"none\" stroke=\"{}\" stroke-width=\"1.5\" points=\"", OneHandColour);
            for (const auto &note : input.result.notes)
            {
                const double shown = std::min(note.usedAtPeak, TankShown) / TankShown;
                html += std::format("{:.1f},{:.1f} ",
                                    CloseUpLeft + (Seconds(note.time) - scale.firstSecond) * PixelsPerSecond,
                                    TankBottom - (TankBottom - TankTop) * shown);
            }
            html += "\"/>";
        }

        void AppendNotes(std::string &html, const ReportInput &input, const Scale &scale)
        {
            for (std::size_t index = 0; index < input.result.notes.size(); ++index)
            {
                const auto &note = input.result.notes[index];
                const double x = CloseUpLeft + (Seconds(note.time) - scale.firstSecond) * PixelsPerSecond;
                const double barTop = LevelBottom - (LevelBottom - LevelTop) * note.level / scale.topLevel;
                const double radius = IsBig(input.chart.notes[note.chartIndex].keyType) ? BigHitRadius : HitRadius;
                html += std::format(
                    "<g class=\"n\" data-i=\"{0}\"><rect class=\"tap\" x=\"{1:.1f}\" y=\"0\" width=\"{2}\" height=\"{3}\"/>"
                    "<rect x=\"{4:.1f}\" y=\"{5:.1f}\" width=\"{6}\" height=\"{7:.1f}\" fill=\"{8}\"/>"
                    "<circle cx=\"{9:.1f}\" cy=\"{10}\" r=\"{11}\" fill=\"{8}\"/></g>",
                    Escaped(NoteInfo(input, index)), x - TapWidth / 2.0, TapWidth, CloseUpHeight, x - BarWidth / 2.0,
                    barTop, BarWidth, LevelBottom - barTop, ColourOf(note.finger), x, LaneY, radius);
            }
        }

        // One row of the close-up that holds a reading graph.
        struct ReadingRow
        {
            const ReadingResult &reading;
            std::string_view name;
            double top{};
            double bottom{};
        };

        // The base of a reading graph: a bar at every note that asks for a read, as tall as the reads it asks
        // for. A note that is read with the notes before it, or that repeats them for nothing, has no bar.
        void AppendReads(std::string &html, const ReportInput &input, const Scale &scale, double width,
                         const ReadingRow &row)
        {
            html += std::format("<text x=\"4\" y=\"{4}\">{5}</text>"
                                "<line class=\"grid\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{2}\" y2=\"{2}\"/>"
                                "<line class=\"axis\" x1=\"{0}\" x2=\"{1:.0f}\" y1=\"{3}\" y2=\"{3}\"/>",
                                CloseUpLeft, width, row.top, row.bottom, row.top + 10.0, row.name);
            for (std::size_t index = 0; index < row.reading.notes.size(); ++index)
            {
                const double reads = row.reading.notes[index].cost;
                if (reads <= 0.0)
                    continue;
                const double x =
                    CloseUpLeft + (Seconds(input.result.notes[index].time) - scale.firstSecond) * PixelsPerSecond;
                const double height = (row.bottom - row.top) * std::min(reads, 1.0);
                html += std::format("<rect class=\"read\" x=\"{:.1f}\" y=\"{:.1f}\" width=\"{}\" height=\"{:.1f}\" "
                                    "fill=\"{}\"/>",
                                    x - BarWidth / 2.0, row.bottom - height, BarWidth, height, ReadingColour);
            }
        }

        void AppendCloseUp(std::string &html, const ReportInput &input, const Scale &scale)
        {
            const double width = CloseUpLeft + scale.Span() * PixelsPerSecond + CloseUpRightPadding;
            html += std::format("<div class=\"scroll\" id=\"scroll\"><svg id=\"closeup\" width=\"{:.0f}\" height=\"{}\">",
                                width, CloseUpHeight);
            AppendCloseUpFrame(html, scale, width);
            html += std::format("<text x=\"4\" y=\"{}\">노트</text><text x=\"4\" y=\"{}\">급</text>"
                                "<text x=\"4\" y=\"{}\">피로</text>",
                                LaneY + 4.0, LevelTop + 10.0, TankTop + 10.0);
            AppendCloseUpSpeeds(html, input, scale, width);
            AppendLongNotes(html, input.chart, scale);
            AppendTankLine(html, input, scale);
            AppendReads(html, input, scale, width, {input.reading, ReadingName, ReadingTop, ReadingBottom});
            AppendNotes(html, input, scale);
            html += "</svg></div>";
        }

        void AppendReadingNumbers(std::string &html, const ReadingParameters &parameters)
        {
            html += std::format("<h2>리딩 숫자</h2><table><tr><th>숫자</th><th>값</th></tr>"
                                "<tr><td>반복 곡선의 볼록한 정도</td><td>{}</td></tr>"
                                "<tr><td>바닥에 닿는 반복 횟수: 주기의 거듭제곱에 곱하는 수</td><td>{}</td></tr>"
                                "<tr><td>바닥에 닿는 반복 횟수: 주기의 지수</td><td>{}</td></tr>"
                                "<tr><td>닿기까지의 곡선이 볼록한 정도</td><td>{}</td></tr>"
                                "<tr><td>같은 간격으로 보는 배수</td><td>{}</td></tr>"
                                "<tr><td>동캇 배율</td><td>{}</td></tr>"
                                "<tr><td>묶어읽기 배율</td><td>{}</td></tr>"
                                "<tr><td>홀수 가산</td><td>{}</td></tr>"
                                "<tr><td>길이 가산 ({}노트를 넘는 1노트마다)</td><td>{}</td></tr>"
                                "<tr><td>끊을 때 바로 앞과 같은 묶음 / 그 앞과 같은 묶음의 몫</td><td>{} / {}</td></tr></table>",
                                parameters.repeatCurve, parameters.repeatArrivalScale, parameters.repeatArrivalPower,
                                parameters.repeatBend, parameters.sameGapRatio, parameters.turnReads,
                                parameters.bundleReads, parameters.oddBundleReads, parameters.freeBundleNotes,
                                parameters.longBundleReads, parameters.againShare, parameters.againBeforeShare);
            html += "<h2>반복주기와 반복 횟수에 따라 남는 리딩</h2><table><tr><th>주기</th>";
            for (const auto period : ListedPeriods)
                html += std::format("<th>{}</th>", period);
            for (const auto repeats : ListedRepeats)
            {
                html += std::format("</tr><tr><td>반복 {}회</td>", repeats);
                for (const auto period : ListedPeriods)
                    html += std::format("<td>{:.2f}</td>",
                                        RepeatedShare(static_cast<double>(period), repeats, parameters));
            }
            html += "</tr><tr><td>바닥</td>";
            for (const auto period : ListedPeriods)
                html += std::format("<td>{:.2f}</td>", RepeatShare(static_cast<double>(period), parameters));
            html += "</tr><tr><td>바닥에 닿는 반복 횟수</td>";
            for (const auto period : ListedPeriods)
                html += std::format("<td>{:.0f}</td>", RepeatArrival(static_cast<double>(period), parameters));
            html += "</tr></table>";
        }

        // The ways of playing side by side: the highest physical and reading value and the difficulty.
        void AppendStyles(std::string &html, const ReportInput &input)
        {
            const auto &parameters = input.styleParameters;
            html += std::format("<h2>타법별 난이도</h2><p class=\"key\">최종 난이도 = ((피지컬′)^{2} + 리딩^{2})^(1/{2}), "
                                "피지컬′ = {0} × (피지컬 ÷ {0})^{1}</p>"
                                "<p class=\"key\">상위 N% = 노트의 N%가 이 값을 넘는다</p>"
                                "<table><tr><th rowspan=\"2\">타법</th><th rowspan=\"2\">피지컬 최고</th>"
                                "<th rowspan=\"2\">리딩 최고</th>",
                                parameters.physicalBase, parameters.physicalPower, parameters.joinPower);
            for (const auto &value : ListedValues)
                html += std::format("<th colspan=\"{}\">{}</th>", ListedShares.size(), value.title);
            html += "</tr><tr>";
            for (std::size_t group = 0; group < ListedValues.size(); ++group)
            {
                for (const auto &listed : ListedShares)
                    html += std::format("<th>{}</th>", listed.title);
            }
            html += "</tr>";
            for (const auto &style : input.styles)
            {
                html += std::format("<tr><td>{}</td><td>{:.0f}</td><td>{:.0f}</td>", style.name, style.peakPhysical,
                                    style.peakReading);
                for (const auto &value : ListedValues)
                {
                    for (const auto &listed : ListedShares)
                        html += std::format("<td>{:.0f}</td>", ValueExceededBy(style, value.value, listed.share));
                }
                html += "</tr>";
            }
            html += "</table>";
        }

        // Beside a goal's mash when the skill was reached with buzzing.
        constexpr std::string_view BuzzMark = "+모노버즈";

        // The goals of every way of playing under one heading: those of a player who buzzes, or of one who does not.
        struct GoalTable
        {
            std::string_view title;
            std::span<const StyleGoals> goals;
        };

        // The goals side by side: the skill each asks of each way of playing.
        void AppendGoalTable(std::string &html, const GoalTable &table, const ReportInput &input)
        {
            const auto scale = ScaleFor(input.levelParameters);
            html += std::format("<h2>{}</h2>", table.title);
            for (const auto &assumption : Assumptions)
            {
                const auto *easiest = EasiestStyle(table.goals, assumption);
                if (easiest == nullptr)
                    continue;
                html += std::format("<p class=\"sum\">{}: 가장 쉬운 타법(풀콤보) <b>{}</b> · 레벨 <b>{:.0f}</b> · SR식 <b>{:.2f}</b></p>",
                                    assumption.title, easiest->name, scale.LevelOf(easiest->skills[StarGoal]),
                                    input.starScale.LevelOf(easiest->skills[StarGoal]));
            }
            html += "<table><tr><th>타법</th>";
            for (const auto &goal : Goals)
                html += std::format("<th>{} ({})</th>", goal.title, goal.widest.title);
            html += "<th>SR식</th></tr>";
            for (const auto &style : table.goals)
            {
                html += std::format("<tr><td>{}</td>", style.name);
                for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                    html += std::format("<td>{:.0f} <small>{:.0f}급 {}{} · 피지컬 {:.0f} · 리딩 {:.0f}</small></td>",
                                        scale.LevelOf(style.skills[goal]), style.skills[goal],
                                        MashJudgements[style.mashes[goal]].title, style.buzzes[goal] ? BuzzMark : "",
                                        style.physicals[goal], style.readings[goal]);
                html += std::format("<td>{:.2f}</td></tr>", input.starScale.LevelOf(style.skills[StarGoal]));
            }
            html += "</table>";
        }

        constexpr std::string_view GoalsTitle = "목표별 난이도";
        constexpr std::string_view GoalsWithoutBuzzTitle = "목표별 난이도 (모노버즈 없음)";

        void AppendGoals(std::string &html, const ReportInput &input)
        {
            AppendGoalTable(html, {GoalsTitle, input.goals}, input);
            html += "<p class=\"key\">값 = 레벨: 그 목표를 절반은 이루는 가장 낮은 실력값(급)을 "
                    "레벨로 바꾼 것. 괄호 = 뭉갤 수 있는 판정 범위, 값 옆 = 급과 그중 가장 쉬운 뭉개기(+모노버즈 = 그 범위에서 모노버즈를 쓴 값), "
                    "피지컬·리딩 = 그렇게 쳤을 때 피지컬 값만, 리딩 값만으로 낸 그 목표의 값."
                    " SR식 = 풀콤보의 급을 osu! 별에 가까운 값으로 바꾼 것</p>";
            AppendGoalTable(html, {GoalsWithoutBuzzTitle, input.goalsWithoutBuzz}, input);
        }

        void AppendGoalNumbers(std::string &html, const GoalParameters &parameters)
        {
            html += std::format("<h2>목표 숫자</h2><table><tr><th>숫자</th><th>값</th></tr>"
                                "<tr><td>가파르기</td><td>{}</td></tr><tr><td>기준 개수</td><td>{}</td></tr>"
                                "<tr><td>게이지 전체</td><td>{}</td></tr>"
                                "<tr><td>게이지 합격</td><td>{}</td></tr><tr><td>게이지 상한</td><td>{}</td></tr>"
                                "<tr><td>게이지 레벨</td><td>{}</td></tr></table>",
                                parameters.steepness, parameters.evenCount,
                                parameters.gaugeTotal, parameters.gaugePass, parameters.gaugeLimit,
                                parameters.gaugeLevel);
        }

        void AppendLevelNumbers(std::string &html, const LevelParameters &parameters)
        {
            const auto scale = ScaleFor(parameters);
            html += std::format("<h2>레벨 숫자</h2><p class=\"key\">레벨 = {:.4g} × ln(1 + 급 ÷ {:.4g})</p>"
                                "<table><tr><th>급</th><th>레벨</th></tr><tr><td>{}</td><td>{}</td></tr>"
                                "<tr><td>{}</td><td>{}</td></tr></table>",
                                scale.scale, scale.bend, parameters.lowDifficulty, parameters.lowLevel,
                                parameters.highDifficulty, parameters.highLevel);
        }

        void AppendStarNumbers(std::string &html, const LevelScale &stars)
        {
            html += std::format("<h2>SR식 숫자</h2><p class=\"key\">SR식 값 = {} × ln(1 + 풀콤보 급 ÷ {})</p>", stars.scale,
                                stars.bend);
        }

        void AppendStyleNumbers(std::string &html, const StyleParameters &parameters)
        {
            html += std::format("<h2>타법 숫자</h2><table><tr><th>숫자</th><th>값</th></tr>"
                                "<tr><td>반대손 리딩 가중치</td><td>{}</td></tr>"
                                "<tr><td>리딩 평균 (앞뒤 ms)</td><td>{}</td></tr>"
                                "<tr><td>손이 쉰 것으로 보는 간격 (ms)</td><td>{}</td></tr>"
                                "<tr><td>피지컬 기준</td><td>{}</td></tr><tr><td>피지컬 지수</td><td>{}</td></tr>"
                                "<tr><td>합 지수</td><td>{}</td></tr>"
                                "<tr><td>단타 간격 = 연타 간격의 배수</td><td>{}</td></tr>"
                                "<tr><td>연타 간격을 찾는 범위 (앞뒤 ms)</td><td>{}</td></tr>"
                                "<tr><td>연타 간격으로 보는 최소 비율</td><td>{}</td></tr>"
                                "<tr><td>단타 간격의 상한 (8비트 BPM)</td><td>{}</td></tr></table>",
                                parameters.offHandReadingWeight, parameters.readingWindowMs, parameters.handRestMs,
                                parameters.physicalBase, parameters.physicalPower, parameters.joinPower,
                                parameters.tempo.beatTimes, parameters.tempo.windowMs, parameters.tempo.commonShare,
                                parameters.tempo.slowestBeatBpm);
        }

        // `values` as a JSON array of numbers with `digits` decimals.
        template <typename Value, typename Read>
        std::string JsonArray(const std::vector<Value> &values, Read read, int digits)
        {
            std::string text = "[";
            for (std::size_t index = 0; index < values.size(); ++index)
                text += std::format("{}{:.{}f}", index > 0 ? "," : "", static_cast<double>(read(values[index])), digits);
            return text + "]";
        }

        constexpr int WholeDigits = 0, TimeDigits = 3, ValueDigits = 4;

        std::string StyleJson(const StyleResult &style)
        {
            const auto &notes = style.notes;
            std::string text = std::format("\"{}\":{{", style.name);
            text += "\"h\":" + JsonArray(notes, [](const StyleNote &note) { return note.hand; }, WholeDigits);
            text += ",\"f\":" + JsonArray(notes, [](const StyleNote &note) { return note.finger; }, WholeDigits);
            text += ",\"ld\":" + JsonArray(notes, [](const StyleNote &note) { return note.startHand; }, WholeDigits);
            text += ",\"second\":" + JsonArray(notes, [](const StyleNote &note) { return note.isStrokeSecond; }, WholeDigits);
            text += ",\"uneven\":" + JsonArray(notes, [](const StyleNote &note) { return note.isUnevenStroke; }, WholeDigits);
            text += ",\"level\":" + JsonArray(notes, [](const StyleNote &note) { return note.handLevel; }, ValueDigits);
            for (std::size_t hand = 0; hand < HandCount; ++hand)
                text += std::format("{}", hand > 0 ? "," : ",\"hand_levels\":[") +
                        JsonArray(notes, [hand](const StyleNote &note) { return note.handLevels[hand]; }, ValueDigits);
            text += "]";
            text += ",\"physical\":" + JsonArray(notes, [](const StyleNote &note) { return note.physical; }, ValueDigits);
            text += ",\"reading\":" + JsonArray(notes, [](const StyleNote &note) { return note.reading; }, ValueDigits);
            text += ",\"final\":" + JsonArray(notes, [](const StyleNote &note) { return note.difficulty; }, ValueDigits);
            text += std::format(",\"peak_physical\":{:.{}f},\"peak_reading\":{:.{}f},\"listed\":{{", style.peakPhysical,
                                ValueDigits, style.peakReading, ValueDigits);
            for (std::size_t value = 0; value < ListedValues.size(); ++value)
            {
                text += std::format("{}\"{}\":[", value > 0 ? "," : "", ListedValues[value].consoleTitle);
                for (std::size_t share = 0; share < ListedShares.size(); ++share)
                    text += std::format("{}{:.{}f}", share > 0 ? "," : "",
                                        ValueExceededBy(style, ListedValues[value].value, ListedShares[share].share),
                                        ValueDigits);
                text += "]";
            }
            return text + "}}";
        }

        // The choices a way of playing is made of, in the order they are listed.
        struct ListedTrait
        {
            StyleChoice StyleTraits::*trait{};
            std::string_view title;
            std::string_view key;
        };
        constexpr std::array ListedTraits{
            ListedTrait{&StyleTraits::hands, "손", "hands"},
            ListedTrait{&StyleTraits::fingers, "키", "fingers"},
            ListedTrait{&StyleTraits::roll, "굴림", "roll"},
            ListedTrait{&StyleTraits::rollRange, "굴리는 구간", "roll_range"},
            ListedTrait{&StyleTraits::turns, "번갈아 치는 구간", "turns"},
            ListedTrait{&StyleTraits::turnStart, "번갈아 시작하는 손", "turn_start"},
            ListedTrait{&StyleTraits::tool, "도구", "tool"},
            ListedTrait{&StyleTraits::strokes, "한 번의 동작", "strokes"},
            ListedTrait{&StyleTraits::offHand, "반대손 피지컬", "off_hand"},
        };

        // `"style_names":[...],"style_traits":{"<way of playing>":{"hands":"main",...},...},"listed_shares":[...]`
        std::string StyleKindsJson(const std::vector<StyleResult> &styles)
        {
            std::string names = "\"style_names\":[", traits = "],\"style_traits\":{";
            for (std::size_t index = 0; index < styles.size(); ++index)
            {
                names += std::format("{}\"{}\"", index > 0 ? "," : "", styles[index].name);
                const auto *style = FindPlayStyle(styles[index].name);
                if (style == nullptr)
                    continue;
                const auto choices = TraitsOf(*style);
                traits += std::format("{}\"{}\":{{", traits.back() == '{' ? "" : ",", style->name);
                for (std::size_t trait = 0; trait < ListedTraits.size(); ++trait)
                    traits += std::format("{}\"{}\":\"{}\"", trait > 0 ? "," : "", ListedTraits[trait].key,
                                          (choices.*ListedTraits[trait].trait).name);
                traits += "}";
            }
            std::string shares = "},\"listed_shares\":[";
            for (std::size_t share = 0; share < ListedShares.size(); ++share)
                shares += std::format("{}{}", share > 0 ? "," : "", ListedShares[share].share);
            return names + traits + shares + "]";
        }

        // `"parameters":{"<name>":<number or "text">,...}`
        std::string SettingsJson(const std::vector<NamedValue> &settings)
        {
            std::string text = "\"parameters\":{";
            for (std::size_t index = 0; index < settings.size(); ++index)
            {
                const auto &setting = settings[index];
                text += std::format("{}\"{}\":{}", index > 0 ? "," : "", setting.name,
                                    setting.isNumber ? setting.text : "\"" + setting.text + "\"");
            }
            return text + "}";
        }

        void AppendStyleKinds(std::string &html, const ReportInput &input)
        {
            html += "<h2>타법 종류</h2><table><tr><th>타법</th>";
            for (const auto &trait : ListedTraits)
                html += std::format("<th>{}</th>", trait.title);
            html += "</tr>";
            for (const auto &result : input.styles)
            {
                const auto *style = FindPlayStyle(result.name);
                if (style == nullptr)
                    continue;
                const auto choices = TraitsOf(*style);
                html += std::format("<tr><td>{}</td>", style->name);
                for (const auto &trait : ListedTraits)
                    html += std::format("<td>{}</td>", (choices.*trait.trait).title);
                html += "</tr>";
            }
            html += "</table>";
        }

        void AppendSettings(std::string &html, const std::vector<NamedValue> &settings)
        {
            if (settings.empty())
                return;
            html += "<h2>설정값 (params.ini)</h2><table><tr><th>이름</th><th>값</th></tr>";
            for (const auto &setting : settings)
                html += std::format("<tr><td>{}</td><td>{}</td></tr>", setting.name, setting.text);
            html += "</table>";
        }

        constexpr int SkillDigits = 2;

        // `"<way of playing>":[<one per goal>,...],...`
        template <typename Write> std::string PerStyleGoals(std::span<const StyleGoals> goals, Write write)
        {
            std::string text;
            for (std::size_t style = 0; style < goals.size(); ++style)
            {
                text += std::format("{}\"{}\":[", style > 0 ? "," : "", goals[style].name);
                for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                    text += (goal > 0 ? "," : "") + write(goals[style], goal);
                text += "]";
            }
            return text;
        }

        // `"goal_names":[...],"goals":{"<way of playing>":[...],...},"goal_levels":{...},"goal_mashes":{...},`
        // `"goal_buzzes":{...},"goal_physicals":{...},"goal_readings":{...},"level_scale":{"scale":...,"bend":...},`
        // `"star_like":{...},"star_scale":{...},"easiest":{...}`
        std::string GoalsJson(std::span<const StyleGoals> goals, const LevelScale &scale, const LevelScale &stars)
        {
            std::string text = "\"goal_names\":[";
            for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                text += std::format("{}\"{}\"", goal > 0 ? "," : "", Goals[goal].key);
            text += "],\"goals\":{" + PerStyleGoals(goals, [](const StyleGoals &style, std::size_t goal) {
                return std::format("{:.{}f}", style.skills[goal], SkillDigits);
            });
            text += "},\"goal_levels\":{" + PerStyleGoals(goals, [&scale](const StyleGoals &style, std::size_t goal) {
                return std::format("{:.{}f}", scale.LevelOf(style.skills[goal]), SkillDigits);
            });
            text += "},\"goal_mashes\":{" + PerStyleGoals(goals, [](const StyleGoals &style, std::size_t goal) {
                return std::format("\"{}\"", MashJudgements[style.mashes[goal]].name);
            });
            text += "},\"goal_buzzes\":{" + PerStyleGoals(goals, [](const StyleGoals &style, std::size_t goal) {
                return std::string(style.buzzes[goal] ? "1" : "0");
            });
            text += "},\"goal_physicals\":{" + PerStyleGoals(goals, [](const StyleGoals &style, std::size_t goal) {
                return std::format("{:.{}f}", style.physicals[goal], SkillDigits);
            });
            text += "},\"goal_readings\":{" + PerStyleGoals(goals, [](const StyleGoals &style, std::size_t goal) {
                return std::format("{:.{}f}", style.readings[goal], SkillDigits);
            });
            text += std::format("}},\"level_scale\":{{\"scale\":{},\"bend\":{}}},\"star_like\":{{", scale.scale, scale.bend);
            for (std::size_t style = 0; style < goals.size(); ++style)
                text += std::format("{}\"{}\":{:.{}f}", style > 0 ? "," : "", goals[style].name,
                                    stars.LevelOf(goals[style].skills[StarGoal]), SkillDigits);
            text += std::format("}},\"star_scale\":{{\"scale\":{},\"bend\":{}}},\"easiest\":{{", stars.scale, stars.bend);
            for (const auto &assumption : Assumptions)
            {
                const auto *easiest = EasiestStyle(goals, assumption);
                if (easiest == nullptr)
                    continue;
                text += std::format("{}\"{}\":{{\"style\":\"{}\",\"full_combo\":{:.{}f},\"level\":{:.{}f},\"star_like\":{:.{}f}}}",
                                    text.back() == '{' ? "" : ",", assumption.key, easiest->name,
                                    easiest->skills[StarGoal], SkillDigits, scale.LevelOf(easiest->skills[StarGoal]),
                                    SkillDigits, stars.LevelOf(easiest->skills[StarGoal]), SkillDigits);
            }
            return text + "}";
        }

        void AppendNumbers(std::string &html, const ReportInput &input)
        {
            const auto &parameters = input.parameters;
            html += std::format("<table><tr><th>판정</th><th>값</th></tr>"
                                "<tr><td>OD</td><td>{:.3g}</td></tr><tr><td>良 범위(ms)</td><td>±{:.3g}</td></tr>"
                                "<tr><td>可 범위(ms)</td><td>±{:.3g}</td></tr></table>",
                                input.overallDifficulty, input.windows.greatMs, input.windows.okMs);
            html += std::format("<table><tr><th>숫자</th><th>값</th></tr>"
                                "<tr><td>속도 지수</td><td>{}</td></tr>"
                                "<tr><td>긴 피로가 되는 타수</td><td>{}</td></tr>"
                                "<tr><td>트릴</td><td>{}</td></tr><tr><td>슬라이드</td><td>{:.3g}</td></tr>"
                                "<tr><td>슬라이드(뭉갤 수 없을 때)</td><td>{:.3g}</td></tr>"
                                "<tr><td>뭉개기 폭(ms)</td><td>{}</td></tr>"
                                "<tr><td>스트림 부담</td><td>{}</td></tr><tr><td>반대손 비율</td><td>{}</td></tr></table>",
                                parameters.speedPower, parameters.longFatigueHits,
                                parameters.trillFactor, parameters.slideFactor, parameters.exactSlideFactor,
                                parameters.mashWindowMs, parameters.streamFactor, parameters.offHandFactor);
            html += "<h2>회복 그래프 (쉰 간격 ÷ 부담을 만든 간격)</h2><table><tr>";
            for (const auto &point : parameters.recovery)
                html += std::format("<th>{}배</th>", point.multiple);
            html += "</tr><tr>";
            for (const auto &point : parameters.recovery)
                html += std::format("<td>{:.0f}%</td>", point.share * PercentPerShare);
            html += "</tr></table>";
            html += std::format("<h2>{:.0f}급이 버티는 속도 (한 손가락 8비트 BPM)</h2><table><tr>", ListedLevel);
            for (const auto hits : ListedHits)
                html += std::format("<th>{}타</th>", hits);
            html += "</tr><tr>";
            for (const auto hits : ListedHits)
                html += std::format("<td>{:.0f}</td>", HeldSpeed(ListedLevel, hits, parameters));
            html += "</tr></table>";
        }
    } // namespace

    std::string ReportHtml(const ReportInput &input)
    {
        const auto scale = ScaleOf(input);
        std::string html = "<!doctype html><html lang=\"ko\"><head><meta charset=\"utf-8\">"
                           "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
        html += std::format("<title>{} [{}]</title><style>{}</style></head><body>", Escaped(input.title),
                            Escaped(input.version), Style);
        html += std::format("<h1>{} [{}]</h1><p class=\"key\">측정기 v{}</p>", Escaped(input.title), Escaped(input.version),
                            MeasureVersion);
        if (input.result.peakNote)
        {
            const auto &peak = input.result.notes[*input.result.peakNote];
            html += std::format("<p class=\"sum\">원핸드 최고 <b>{:.0f}</b>급 · {} · 분업 최고 {:.0f}급 · "
                                "완전양타 최고 {:.0f}급 · {} {:.0f}회 · 노트 {}개</p>",
                                input.result.peakLevel, Clock(Seconds(peak.time)), input.result.perColourPeakLevel,
                                input.result.alternatingPeakLevel, ReadingName, input.reading.reads,
                                input.result.notes.size());
        }
        else
        {
            html += "<p class=\"sum\">칠 노트가 없습니다.</p>";
        }
        AppendStyles(html, input);
        AppendGoals(html, input);
        AppendStyleKinds(html, input);
        html += "<h2>원핸드</h2>";
        AppendSpeedOverview(html, input, scale, OneHandSeries(input.result));
        html += "<h2>분업</h2>";
        AppendSpeedOverview(html, input, scale, PerColourSeries(input.result));
        html += "<h2>누적 피지컬 (급)</h2>";
        html += std::format("<p class=\"key\"><i style=\"background:{}\"></i>원핸드<i style=\"background:{}\"></i>분업 동"
                            "<i style=\"background:{}\"></i>분업 캇<i style=\"background:{}\"></i>완전양타</p>",
                            OneHandColour, DonColour, KatColour, AlternatingColour);
        AppendOverview(html, input, scale);
        html += "<h2>자세히</h2><div id=\"info\"></div>";
        AppendCloseUp(html, input, scale);
        html += "<h2>숫자</h2>";
        AppendNumbers(html, input);
        AppendReadingNumbers(html, input.readingParameters);
        AppendStyleNumbers(html, input.styleParameters);
        AppendGoalNumbers(html, input.goalParameters);
        AppendLevelNumbers(html, input.levelParameters);
        AppendStarNumbers(html, input.starScale);
        AppendSettings(html, input.settings);
        html += std::format("<script>{}</script></body></html>", Script);
        return html;
    }

    std::string StyleDataJson(const ReportInput &input)
    {
        const auto &hits = input.result.notes;
        const auto &reading = input.reading;
        std::string text = "{\"t\":" + JsonArray(hits, [](const OneHandNote &hit) { return Milliseconds(hit.time); }, TimeDigits);
        text += ",\"c\":" + JsonArray(hits, [](const OneHandNote &hit) { return hit.finger; }, WholeDigits);
        text += std::format(",\"version\":\"{}\"", MeasureVersion);
        text += std::format(",\"od\":{},\"great\":{},\"ok\":{},\"mash\":{}", input.overallDifficulty,
                            input.windows.greatMs, input.windows.okMs, input.parameters.mashWindowMs);
        text += ",\"point\":" +
                JsonArray(reading.notes, [](const ReadingNote &note) { return note.isReadingPoint ? 1 : 0; }, WholeDigits);
        text += ",\"kind\":" + JsonArray(reading.notes,
                                         [&reading](const ReadingNote &note) {
                                             return note.isReadingPoint ? static_cast<int>(reading.tree.groups[note.group].kind) : 0;
                                         },
                                         WholeDigits);
        text += ",\"reads\":" + JsonArray(reading.notes, [](const ReadingNote &note) { return note.cost; }, ValueDigits);
        text += ",\"speed\":" + JsonArray(reading.notes, [](const ReadingNote &note) { return note.speed; }, ValueDigits);
        text += "," + GoalsJson(input.goals, ScaleFor(input.levelParameters), input.starScale);
        // The same names once more for a player who never buzzes.
        text += ",\"no_buzz\":{" + GoalsJson(input.goalsWithoutBuzz, ScaleFor(input.levelParameters), input.starScale) + "}";
        text += ",\"mono_buzz\":" + JsonArray(input.buzzes.leaders, [](std::size_t leader) { return leader; }, WholeDigits);
        text += ",\"mono_buzz_strength\":" + JsonArray(input.buzzes.strengths, [](double strength) { return strength; }, ValueDigits);
        text += ",\"mono_buzz_unrested\":" + JsonArray(input.buzzes.unrested, [](std::size_t hit) { return hit; }, WholeDigits);
        text += "," + StyleKindsJson(input.styles);
        text += "," + SettingsJson(input.settings);
        text += ",\"styles\":{";
        for (std::size_t index = 0; index < input.styles.size(); ++index)
            text += (index > 0 ? "," : "") + StyleJson(input.styles[index]);
        return text + "}}";
    }

    bool WriteStyleData(const std::filesystem::path &path, const ReportInput &input)
    {
        std::ofstream file(path, std::ios::binary);
        if (!file)
            return false;
        file << StyleDataJson(input);
        return static_cast<bool>(file);
    }

    bool WriteReport(const std::filesystem::path &path, const ReportInput &input)
    {
        std::ofstream file(path, std::ios::binary);
        if (!file)
            return false;
        file << ReportHtml(input);
        return static_cast<bool>(file);
    }
} // namespace rhythm_difficulty
