#include "GoalTests.h"
#include "ChartMeasure.h"
#include "GoalDifficulty.h"
#include "LevelScale.h"
#include "Version.h"
#include "ParameterFile.h"
#include "OsuChartReader.h"
#include <array>
#include <chrono>
#include <stop_token>
#include <thread>
#include <utility>
#include <cmath>
#include <vector>
#include <string>
#include <limits>
#include <format>
#include <numbers>
#include <sstream>

using namespace rhythm_difficulty;
using namespace test_support;

namespace
{
    // `count` hits of `difficulty`.
    std::vector<double> Flat(std::size_t count, double difficulty)
    {
        return std::vector<double>(count, difficulty);
    }

    // `easy` then `hard` hits, or the hard ones first.
    std::vector<double> TwoParts(std::size_t easyCount, double easy, std::size_t hardCount, double hard, bool hardFirst)
    {
        std::vector<double> hits(easyCount, easy);
        hits.insert(hardFirst ? hits.begin() : hits.end(), hardCount, hard);
        return hits;
    }

    // A hit at one's own skill is failed so rarely that 100 of them are all hit half of the time; one 20% over it
    // is failed 38 times as often.
    void AHitOverOnesSkillIsFailedFarMoreOften()
    {
        const GoalParameters parameters;
        const double own = FailChance(200.0, 200.0, parameters);
        CheckNear(std::pow(1.0 - own, 100.0), 0.5, 1e-9, "100 hits at one's skill");
        CheckNear(FailChance(240.0, 200.0, parameters), 1.0 - std::pow(0.5, std::pow(1.2, 20.0) / 100.0), 1e-9,
                  "20% over one's skill");
        Check(FailChance(280.0, 200.0, parameters) > 0.99, "40% over one's skill is nearly always failed.");
        Check(FailChance(160.0, 200.0, parameters) < 1e-4, "20% under one's skill is nearly never failed.");
        CheckNear(FailChance(0.0, 200.0, parameters), 0.0, 1e-12, "A hit without difficulty");
        Check(FailChance(300.0, 250.0, parameters) < FailChance(300.0, 200.0, parameters), "More skill fails less.");
    }

    // No failed hit: 100 hits at 300 ask for 300, fewer for less, more for more; a single hard hit decides it
    // among easy ones.
    void HittingEveryHitAsksMoreTheMoreHardHitsThereAre()
    {
        const GoalParameters parameters;
        CheckNear(SkillToHitAll(Flat(100, 300.0), parameters), 300.0, 1e-9, "100 hits at 300");
        CheckNear(SkillToHitAll(Flat(1, 300.0), parameters), 300.0 * std::pow(0.01, 1.0 / 20.0), 1e-9, "One hit");
        const double seven = SkillToHitAll(TwoParts(993, 150.0, 7, 300.0, false), parameters);
        const double seventy = SkillToHitAll(TwoParts(930, 150.0, 70, 300.0, false), parameters);
        const double many = SkillToHitAll(TwoParts(300, 150.0, 700, 300.0, false), parameters);
        Check(seven < seventy && seventy < 300.0 && many > 300.0, "7, 70 and 700 hard hits in a row of skills.");
        CheckNear(seven, 300.0 * std::pow((7.0 + 993.0 * std::pow(0.5, 20.0)) / 100.0, 1.0 / 20.0), 1e-9,
                  "The loads of the hits add up");
        CheckNear(SkillToHitAll(TwoParts(993, 150.0, 7, 300.0, true), parameters), seven, 1e-9,
                  "Where the hard hits are does not matter");
        // The skill is where every hit is hit half of the time.
        double all = 1.0;
        for (const double hit : TwoParts(930, 150.0, 70, 300.0, false))
            all *= 1.0 - FailChance(hit, seventy, parameters);
        CheckNear(all, 0.5, 1e-9, "The chance of a full combo at that skill");

        GoalParameters steep;
        steep.steepness = 400.0;
        const double sharp = SkillToHitAll(TwoParts(900, 2000.0, 100, 5000.0, false), steep);
        Check(std::isfinite(sharp), "A steep curve and high values stay finite.");
        CheckNear(sharp, 5000.0, 1.0, "A steep curve leaves the hardest hits");
        GoalParameters fewer;
        fewer.evenCount = 10.0;
        CheckNear(SkillToHitAll(Flat(10, 300.0), fewer), 300.0, 1e-9, "Another even count");
    }
    // Whatever the hits are, a player of the skill fails as many of them on average as the accuracy allows.
    void TheSkillFailsWhatTheAccuracyAllows()
    {
        std::vector<double> spread, mostlyNothing(200, 0.0);
        for (int hit = 0; hit < 1500; ++hit)
            spread.push_back(20.0 + 0.3 * (hit * 7919 % 1500));
        for (int hit = 0; hit < 40; ++hit)
            mostlyNothing[static_cast<std::size_t>(hit) * 5] = 100.0 + hit;
        const std::vector<double> flat = Flat(1000, 300.0);
        const std::vector<double> parted = TwoParts(995, 150.0, 5, 600.0, false);
        const std::array charts{&std::as_const(spread), &std::as_const(mostlyNothing), &flat, &parted};
        for (const double share : {0.99, 0.96, 0.90, 0.85})
        {
            GoalParameters parameters;
            parameters.accuracyShare = share;
            for (const auto *hits : charts)
            {
                const double skill = SkillForAccuracy(*hits, parameters);
                double failed = 0.0;
                for (const double difficulty : *hits)
                    failed += FailChance(difficulty, skill, parameters);
                CheckNear(failed / static_cast<double>(hits->size()), 1.0 - share, 1e-9, "The share that is failed");
            }
        }
        GoalParameters loose;
        loose.accuracyShare = 0.85;
        CheckNear(SkillForAccuracy(TwoParts(95, 0.0, 5, 600.0, false), loose), 0.0, 1e-12, "All that can be failed may be");
    }


    // 99%: a few hits far over one's skill may be failed, so they do not count; a hundredth of the hits is the limit.
    void TheAccuracyGoalLeavesOutAFewHardHits()
    {
        const GoalParameters parameters;
        // A flat chart: every hit is failed with the chance 0.01.
        const double load = -std::log(0.99) * 100.0 / std::numbers::ln2;
        CheckNear(SkillForAccuracy(Flat(1000, 300.0), parameters), 300.0 / std::pow(load, 1.0 / 20.0), 1e-6,
                  "A flat chart");
        const double few = SkillForAccuracy(TwoParts(995, 150.0, 5, 600.0, false), parameters);
        const double more = SkillForAccuracy(TwoParts(980, 150.0, 20, 600.0, false), parameters);
        Check(few < 200.0, "Five hits in a thousand may all be failed.");
        Check(more > 400.0, "Twenty in a thousand may not.");
        Check(SkillToHitAll(TwoParts(995, 150.0, 5, 600.0, false), parameters) > 500.0, "A full combo needs them.");
        GoalParameters loose;
        loose.accuracyShare = 0.95;
        Check(SkillForAccuracy(TwoParts(980, 150.0, 20, 600.0, false), loose) < 200.0, "95% leaves out twenty.");
        TheSkillFailsWhatTheAccuracyAllows();
    }

    // The clear: the game's gauge starts empty, gains 120 over the chart and loses 9 times a hit's gain per failed
    // hit, so a flat chart is cleared with 5% failed; a hard start costs nothing, a hard end must be played.
    void TheClearFollowsTheGauge()
    {
        const GoalParameters parameters;
        const double load = -std::log(0.95) * 100.0 / std::numbers::ln2;
        CheckNear(SkillToClear(Flat(1000, 300.0), parameters), 300.0 / std::pow(load, 1.0 / 20.0), 1e-6,
                  "A flat chart is cleared with one hit in twenty failed");
        const double first = SkillToClear(TwoParts(700, 150.0, 300, 300.0, true), parameters);
        const double last = SkillToClear(TwoParts(700, 150.0, 300, 300.0, false), parameters);
        Check(first < 160.0, "A hard start is lost on an empty gauge; the easy rest fills it.");
        Check(last > 250.0, "A hard end takes the gauge down.");
        GoalParameters gentle;
        gentle.gaugeLevel = 1.0;
        Check(SkillToClear(TwoParts(700, 150.0, 300, 300.0, false), gentle) < last, "A lower HP level is easier.");
        Check(SkillToClear(Flat(1000, 300.0), parameters) < SkillForAccuracy(Flat(1000, 300.0), parameters),
              "A clear asks less than 99%.");
        GoalParameters strict;
        strict.gaugePass = 90.0;
        Check(SkillToClear(Flat(1000, 300.0), strict) > SkillToClear(Flat(1000, 300.0), parameters),
              "A higher pass line asks more.");
    }

    void GoalsWithoutHitsAreZero()
    {
        const GoalParameters parameters;
        const std::vector<double> none;
        for (const auto &goal : Goals)
        {
            CheckNear(SkillFor(goal, none, parameters), 0.0, 1e-12, "No hits");
            CheckNear(SkillFor(goal, Flat(50, 0.0), parameters), 0.0, 1e-12, "Hits without difficulty");
        }
    }

    // 200,000 hits: each goal is one pass over the hits per step of its search.
    void LongChartsAreMeasuredQuickly()
    {
        const GoalParameters parameters;
        std::vector<double> hits;
        for (std::size_t index = 0; index < 200000; ++index)
            hits.push_back(100.0 + static_cast<double>(index % 400));
        const auto start = std::chrono::steady_clock::now();
        for (const auto &goal : Goals)
            Check(SkillFor(goal, hits, parameters) > 100.0, "A skill for the long chart.");
        const auto took = std::chrono::steady_clock::now() - start;
        Check(took < std::chrono::seconds(20), "The goals of 200,000 hits take seconds at most.");
    }

    void GoalNumbersAreReadFromTheFile()
    {
        std::istringstream text("goal_steepness = 30\ngoal_even_count = 50\ngauge_total = 100\n"
                                "gauge_pass = 70\ngauge_limit = 90\ngauge_level = 4\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "Every goal name is known.");
        CheckNear(file.goal.steepness, 30.0, 1e-12, "goal_steepness");
        CheckNear(file.goal.evenCount, 50.0, 1e-12, "goal_even_count");
        CheckNear(file.goal.gaugeTotal, 100.0, 1e-12, "gauge_total");
        CheckNear(file.goal.gaugePass, 70.0, 1e-12, "gauge_pass");
        CheckNear(file.goal.gaugeLimit, 90.0, 1e-12, "gauge_limit");
        CheckNear(file.goal.gaugeLevel, 4.0, 1e-12, "gauge_level");

        // A pass line no play can reach, or a share that is not a share: the defaults, and one problem.
        const auto unusableLines = {"gauge_pass = 130\n", "gauge_limit = 50\n", "goal_steepness = 0\n"};
        std::istringstream gone("goal_accuracy = 0.98\n");
        Check(ReadParameters(gone).problems.size() == 1, "The accuracy is each goal's own: the file has no name for it.");
        for (const auto *bad : unusableLines)
        {
            std::istringstream unusable(bad);
            const auto fallen = ReadParameters(unusable);
            Check(fallen.problems.size() == 1, "One problem for goal numbers that cannot be used.");
            CheckNear(fallen.goal.gaugePass, 60.0, 1e-12, "The default pass line");
            CheckNear(fallen.goal.steepness, 20.0, 1e-12, "The default steepness");
        }
    }

    // The skill `goal` asks of each way of playing of `chart` when the hits are mashed by `mash`, buzzed within
    // that window or not.
    std::vector<double> SkillsWith(const Goal &goal, const MashJudgement &mash, bool buzzes, const ChartInput &chart,
                                   const JudgementWindows &windows, const ParameterFile &file)
    {
        auto parameters = file.parameters;
        parameters.mashWindowMs = MashWindowMs(mash, windows);
        const auto buzz = buzzes ? BuzzFor(file, windows, parameters.mashWindowMs) : BuzzWindow{};
        std::vector<double> skills;
        for (const auto &style : MeasureChart(chart, file, parameters, buzz).styles)
            skills.push_back(SkillFor(goal, Difficulties(style), file.goal));
        return skills;
    }

    // Beside each skill stand the goal's value from the physical values alone and from the reading values alone,
    // both of the play the skill was reached with: the same mash, buzzed or not.
    void PhysicalAndReadingAreThoseOfThePlayTaken(const ChartGoals &goals, const ChartInput &chart,
                                                  const JudgementWindows &windows, const ParameterFile &file)
    {
        bool physicalDiffers = false;
        for (const auto *kind : {&goals.withBuzz, &goals.withoutBuzz})
        {
            for (std::size_t style = 0; style < kind->size(); ++style)
            {
                const auto &taken = (*kind)[style];
                for (std::size_t goal = 0; goal < Goals.size(); ++goal)
                {
                    auto parameters = file.parameters;
                    parameters.mashWindowMs = MashWindowMs(MashJudgements[taken.mashes[goal]], windows);
                    const auto buzz = taken.buzzes[goal] ? BuzzFor(file, windows, parameters.mashWindowMs) : BuzzWindow{};
                    const auto played = MeasureChart(chart, file, parameters, buzz).styles[style];
                    CheckNear(taken.physicals[goal], SkillFor(Goals[goal], Physicals(played), file.goal), 1e-9,
                              "The goal from the physical values of the play taken");
                    CheckNear(taken.readings[goal], SkillFor(Goals[goal], Readings(played), file.goal), 1e-9,
                              "The goal from the reading values of the play taken");
                    Check(taken.physicals[goal] > 0.0 && taken.readings[goal] > 0.0, "Both sides ask for some skill.");
                    physicalDiffers = physicalDiffers || std::abs(taken.physicals[goal] - taken.skills[goal]) > 1e-6;
                }
            }
        }
        Check(physicalDiffers, "The physical side is a value of its own, not the skill again.");
    }

    // The goals of a chart: a perfect play and the accuracy may mash within the 良 window, the full combo and the
    // clear within the 可 window, and each takes the easiest of the mashes up to its own. A wider window never
    // makes a goal harder, also where mashing wider does.
    // The index in Goals of the first accuracy goal, 99%: the accuracies follow the perfect play and the full combo.
    constexpr std::size_t FirstAccuracy = 2;

    void EachGoalTakesTheEasiestMashItAllows()
    {
        const ChartInput chart{"Taiko", Pattern("ddk dkk d kkdd dk", 12, 90.0)};
        // The runs of the pattern are short and its hits lie apart: here the buzz counts in full from two hits on
        // and takes the hits within the whole window.
        ParameterFile file;
        file.buzzFromHits = 1.0;
        file.buzzFullHits = 2.0;
        file.buzzWidth = 2.0;
        const JudgementWindows windows = OsuTaikoWindows(7.0);
        const auto measure = MeasureGoals({chart, windows, file});
        Check(measure.end == MeasureEnd::Measured, "A chart with usable numbers is measured.");
        const auto &measured = measure.goals;
        const auto &goals = measured.withBuzz;
        const auto &unbuzzedGoals = measured.withoutBuzz;
        Check(goals.size() == PlayStyles().size(), "One per way of playing.");
        Check(unbuzzedGoals.size() == goals.size(), "And one per way of playing for a player who never buzzes.");
        CheckNear(MashWindowMs(NoMash, windows), 0.0, 1e-12, "No mashing");
        CheckNear(MashWindowMs(OkMash, windows), windows.okMs, 1e-12, "The 可 window");

        bool narrowerTaken = false, widerIsHarder = false, differs = false, buzzTaken = false, buzzLeft = false;
        bool buzzHelps = false, lowerIsEasier = false;
        for (std::size_t goal = 0; goal < Goals.size(); ++goal)
        {
            const bool wide = Goals[goal].widest.name == OkMash.name;
            std::vector<std::vector<double>> skills, buzzed;
            for (const auto &mash : MashJudgements)
            {
                skills.push_back(SkillsWith(Goals[goal], mash, false, chart, windows, file));
                buzzed.push_back(SkillsWith(Goals[goal], mash, true, chart, windows, file));
            }
            for (std::size_t style = 0; style < goals.size(); ++style)
            {
                double easiest = std::min({skills[0][style], skills[1][style], buzzed[1][style]});
                if (wide)
                    easiest = std::min({easiest, skills[2][style], buzzed[2][style]});
                CheckNear(goals[style].skills[goal], easiest, 1e-9, "The easiest mash the goal allows, buzzed or not");
                // A player who never buzzes: the easiest mash of the plays without buzzing, and its own mash.
                double unbuzzed = std::min(skills[0][style], skills[1][style]);
                if (wide)
                    unbuzzed = std::min(unbuzzed, skills[2][style]);
                const auto &plain = unbuzzedGoals[style];
                CheckNear(plain.skills[goal], unbuzzed, 1e-9, "Without buzzing: the easiest mash of the plays without it");
                Check(!plain.buzzes[goal], "Without buzzing no value is a buzzed one.");
                CheckNear(plain.skills[goal], skills[plain.mashes[goal]][style], 1e-9, "Without buzzing the mash named is the one used");
                Check(goals[style].skills[goal] <= plain.skills[goal] + 1e-12, "Being free to buzz never makes a goal harder.");
                buzzHelps = buzzHelps || goals[style].skills[goal] < plain.skills[goal] - 1e-6;
                const std::size_t taken = goals[style].mashes[goal];
                Check(taken <= (wide ? 2U : 1U), "Never a mash wider than the goal's.");
                const bool buzzes = goals[style].buzzes[goal];
                CheckNear(goals[style].skills[goal], (buzzes ? buzzed : skills)[taken][style], 1e-9,
                          "The mash named, buzzed or not, is the one used");
                Check(!buzzes || buzzed[taken][style] < skills[taken][style], "Buzzing is named only where it is easier.");
                buzzTaken = buzzTaken || buzzes;
                buzzLeft = buzzLeft || !buzzes;
                narrowerTaken = narrowerTaken || taken < (wide ? 2U : 1U);
                widerIsHarder = widerIsHarder || skills[2][style] > skills[1][style] + 1e-6;
            }
        }
        Check(widerIsHarder, "Mashing wider is harder somewhere: the pattern covers the case.");
        Check(narrowerTaken, "Somewhere a narrower mash than the widest allowed is the easiest.");
        Check(buzzTaken && buzzLeft, "Buzzing is the easiest somewhere and not elsewhere: the pattern covers both.");
        Check(buzzHelps, "Somewhere the player who buzzes has it easier than the one who does not.");
        PhysicalAndReadingAreThoseOfThePlayTaken(measured, chart, windows, file);
        for (const auto &style : goals)
        {
            // 99%, 96%, 90%, 85%: each asks no more than the one before it, and 99% no more than a perfect play.
            for (std::size_t goal = FirstAccuracy + 1; goal < Goals.size(); ++goal)
                Check(style.skills[goal] <= style.skills[goal - 1], "A lower accuracy is never harder.");
            Check(style.skills[FirstAccuracy] <= style.skills[0], "99% is never harder than a perfect play.");
            Check(style.skills[StarGoal] <= style.skills[0], "A full combo is never harder than a perfect play.");
            Check(style.skills[Goals.size() - 1] > 0.0, "The lowest accuracy asks for some skill.");
            differs = differs || style.skills[StarGoal] < style.skills[0] - 1e-6;
            lowerIsEasier = lowerIsEasier || style.skills[Goals.size() - 1] < style.skills[FirstAccuracy] - 1e-6;
        }
        Check(differs, "The wider window makes the full combo easier somewhere.");
        Check(lowerIsEasier, "85% is easier than 99% somewhere.");
        Check(Goals.size() == 6 && Goals.back().key == "accuracy_85", "Six goals: a perfect play, a full combo and four accuracies.");
        Check(*Goals[4].share == 0.90 && Goals[4].widest.name == OkMash.name, "90% may mash within the 可 window.");
        Check(*Goals[3].share == 0.96 && Goals[3].widest.name == GreatMash.name, "96% within the 良 window.");
        Check(!Goals[StarGoal].share && Goals[FirstAccuracy].key == "accuracy_99", "The full combo is no accuracy; 99% is the first.");

        const MeasuredChart reported(chart);
        auto input = reported.Report("Goals", "Test");
        input.goals = goals;
        input.goalsWithoutBuzz = unbuzzedGoals;
        const auto html = ReportHtml(input);
        Check(html.find("목표별 난이도") != std::string::npos, "The report has the goals.");
        const auto heads = "<th>퍼펙트 (良)</th><th>풀콤보 (可)</th><th>99% (良)</th><th>96% (良)</th><th>90% (可)</th><th>85% (可)</th><th>SR식</th>";
        Check(html.find(heads) != std::string::npos, "Each goal with the widest window it may mash within.");
        const auto &last = goals.back();
        const auto levels = ScaleFor(LevelParameters{});
        const auto cell = std::format("<td>{:.0f} <small>{:.0f}급 {}{} · 피지컬 {:.0f} · 리딩 {:.0f}</small></td>",
                                      levels.LevelOf(last.skills[0]), last.skills[0], MashJudgements[last.mashes[0]].title,
                                      last.buzzes[0] ? "+모노버즈" : "", last.physicals[0], last.readings[0]);
        Check(html.find(cell) != std::string::npos, "Each level with its skill, the mash it was reached with and its two sides.");
        Check(html.find("<h2>목표별 난이도 (모노버즈 없음)</h2>") != std::string::npos, "The goals without buzzing have their own table.");
        Check(html.find("<h2>레벨 숫자</h2>") != std::string::npos, "The level numbers are listed.");
        const auto *easiest = EasiestStyle(goals, Assumptions.front());
        Check(easiest != nullptr, "A chart with ways of playing has an easiest one.");
        for (const auto &style : goals)
        {
            if (Holds(Assumptions.front(), *FindPlayStyle(style.name)))
                Check(easiest->skills[StarGoal] <= style.skills[StarGoal], "No way of playing with keys has an easier full combo.");
        }
        const auto star = DefaultStarScale.LevelOf(easiest->skills[StarGoal]);
        CheckNear(star, 5.16 * std::log(1.0 + easiest->skills[StarGoal] / 109.0), 1e-12, "The star-like value");
        Check(html.find(std::format("키보드: 가장 쉬운 타법(풀콤보) <b>{}</b> · 레벨 <b>{:.0f}</b> · SR식 <b>{:.2f}</b>", easiest->name,
                                    levels.LevelOf(easiest->skills[StarGoal]), star)) != std::string::npos,
              "The report names the easiest way of playing with its level and star-like value.");
        Check(html.find(std::format("<td>{:.2f}</td></tr>", DefaultStarScale.LevelOf(last.skills[StarGoal]))) !=
                  std::string::npos,
              "And every way of playing has its star-like value.");
        Check(html.find(std::format("측정기 v{}", MeasureVersion)) != std::string::npos, "The report names the version.");
        Check(html.find("게이지 레벨</td><td>9</td>") != std::string::npos, "The goal numbers are listed.");
        const auto json = StyleDataJson(input);
        Check(json.find("\"goal_names\":[\"perfect\",\"full_combo\",\"accuracy_99\",\"accuracy_96\",\"accuracy_90\",\"accuracy_85\"]") != std::string::npos,
              "The JSON names the goals.");
        Check(json.find(std::format("\"{}\":[{:.2f},", last.name, last.skills[0])) != std::string::npos,
              "The JSON holds the skills of a way of playing.");
        const auto mashes = std::format("\"goal_mashes\":{{\"{}\":[\"{}\",", goals.front().name,
                                        MashJudgements[goals.front().mashes[0]].name);
        Check(json.find(mashes) != std::string::npos, "The JSON names the mash of each skill.");
        Check(json.find(std::format("\"goal_levels\":{{\"{}\":[{:.2f},", goals.front().name,
                                    levels.LevelOf(goals.front().skills[0]))) != std::string::npos,
              "The JSON holds the level of each skill.");
        Check(json.find(std::format("\"level_scale\":{{\"scale\":{},\"bend\":{}}}", levels.scale, levels.bend)) !=
                  std::string::npos,
              "And the curve the levels are on.");
        Check(json.find(std::format("\"star_like\":{{\"{}\":{:.2f},", goals.front().name,
                                    DefaultStarScale.LevelOf(goals.front().skills[StarGoal]))) != std::string::npos,
              "The JSON holds the star-like value of each way of playing.");
        Check(json.find(std::format("\"easiest\":{{\"keyboard\":{{\"style\":\"{}\",\"full_combo\":{:.2f},", easiest->name,
                                    easiest->skills[StarGoal])) != std::string::npos,
              "And the easiest way of playing.");
        Check(json.find("\"star_scale\":{\"scale\":5.16,\"bend\":109}") != std::string::npos, "With the curve of the value.");
        Check(json.find(std::format("\"goal_physicals\":{{\"{}\":[{:.2f},", goals.front().name, goals.front().physicals[0])) !=
                  std::string::npos,
              "The JSON has each goal's physical side.");
        Check(json.find(std::format("\"goal_readings\":{{\"{}\":[{:.2f},", goals.front().name, goals.front().readings[0])) !=
                  std::string::npos,
              "And its reading side.");
        Check(json.find(std::format("\"no_buzz\":{{\"goal_names\":[\"perfect\",\"full_combo\",\"accuracy_99\",\"accuracy_96\",\"accuracy_90\",\"accuracy_85\"],\"goals\":{{\"{}\":[{:.2f},",
                                    unbuzzedGoals.front().name, unbuzzedGoals.front().skills[0])) != std::string::npos,
              "The goals without buzzing stand under their own name with the same names inside.");
        Check(json.find(std::format("\"version\":\"{}\"", MeasureVersion)) != std::string::npos, "The JSON names the version.");
        Check(html.find("<p class=\"sum\">마이바찌 + 롤처리: 가장 쉬운 타법(풀콤보) <b>") != std::string::npos,
              "Each assumption has its own easiest way of playing in the report.");
        Check(json.find("\"sticks_double_strokes\":{\"style\":\"") != std::string::npos, "And in the JSON.");
        Check(EasiestStyle({}, Assumptions.front()) == nullptr, "Without ways of playing there is no easiest one.");

        const ChartInput empty{"Taiko", {}};
        const auto none = MeasureGoals({empty, windows, file}).goals;
        Check(none.withBuzz.size() == none.withoutBuzz.size(), "Both kinds of goals without hits.");
        for (const auto &style : none.withBuzz)
        {
            CheckNear(style.skills[1], 0.0, 1e-12, "A chart without hits");
            CheckNear(style.physicals[1] + style.readings[1], 0.0, 1e-12, "A chart without hits has no side either");
            Check(style.mashes[1] == 0, "Nothing to mash without hits.");
        }
    }

    // What a game asks of the calculator: the numbers alone, one way of playing's graphs when they are shown,
    // an end when it is told to stop, and a reason as a value when a chart cannot be measured.
    void TheGraphsOfOneWayOfPlayingAreMeasuredApart()
    {
        const ChartInput chart{"Taiko", Pattern("ddk dkk d kkdd dk", 12, 90.0)};
        ParameterFile file;
        file.buzzFromHits = 1.0;
        file.buzzFullHits = 2.0;
        file.buzzWidth = 2.0;
        const JudgementWindows windows = OsuTaikoWindows(7.0);
        const MeasureInput input{chart, windows, file};
        const auto goals = MeasureGoals(input).goals;
        const auto styles = PlayStyles();
        bool buzzed = false;
        for (std::size_t style = 0; style < styles.size(); ++style)
        {
            // The play the full combo's value was reached with: its graphs are the values that value is made of.
            const Loosening taken{goals.withBuzz[style].mashes[StarGoal], goals.withBuzz[style].buzzes[StarGoal]};
            buzzed = buzzed || taken.buzzes;
            const auto graph = MeasureStyleGraph(input, styles[style], taken);
            Check(graph.end == MeasureEnd::Measured, "The graphs of a measurable chart are measured.");
            Check(graph.times.size() == graph.style.notes.size(), "One time per hit.");
            Check(graph.style.name == styles[style].name, "The graphs are those of the way of playing asked for.");
            CheckNear(SkillFor(Goals[StarGoal], Difficulties(graph.style), file.goal), goals.withBuzz[style].skills[StarGoal],
                      1e-9, "The full combo's value from the graphs of the play it names");
            CheckNear(SkillFor(Goals[StarGoal], Physicals(graph.style), file.goal), goals.withBuzz[style].physicals[StarGoal],
                      1e-9, "And its physical side");
        }
        Check(buzzed, "Somewhere the play taken is a buzzed one: the pattern covers it.");
        const auto first = MeasureStyleGraph(input, styles.front(), {});
        Check(first.times.front() == chart.notes.front().time, "The times are those of the chart's hits.");

        // Under each assumption the easiest way of playing is picked goal by goal.
        for (std::size_t goal = 0; goal < Goals.size(); ++goal)
        {
            const auto *easiest = EasiestStyle(goals.withBuzz, Assumptions.front(), goal);
            for (const auto &style : goals.withBuzz)
            {
                if (Holds(Assumptions.front(), *FindPlayStyle(style.name)))
                    Check(easiest->skills[goal] <= style.skills[goal], "No way of playing with keys is easier for the goal.");
            }
        }
    }

    void AMeasurementEndsWhenToldToStop()
    {
        // Long enough that measuring it all takes far longer than the wait below.
        const ChartInput chart{"Taiko", Pattern("ddkdkkdkddkkdkdk", 1500, 70.0)};
        const ParameterFile file;
        const JudgementWindows windows = OsuTaikoWindows(7.0);
        std::stop_source source;
        source.request_stop();
        const auto stopped = MeasureGoals({chart, windows, file, source.get_token()});
        Check(stopped.end == MeasureEnd::Stopped, "A measurement told to stop ends as stopped.");
        Check(stopped.goals.withBuzz.empty() && stopped.goals.withoutBuzz.empty(), "And gives no values.");
        const auto graph = MeasureStyleGraph({chart, windows, file, source.get_token()}, PlayStyles().front(), {});
        Check(graph.end == MeasureEnd::Stopped, "The graphs too.");
        Check(graph.times.empty() && graph.style.notes.empty(), "Without values.");

        // Told to stop while it measures: it ends soon after, not at the end of the chart.
        std::stop_source later;
        const auto from = std::chrono::steady_clock::now();
        std::jthread teller([&later] {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            later.request_stop();
        });
        const auto cut = MeasureGoals({chart, windows, file, later.get_token()});
        const auto took = std::chrono::steady_clock::now() - from;
        Check(cut.end == MeasureEnd::Stopped, "Told to stop on the way, it ends as stopped.");
        Check(took < std::chrono::seconds(2), "And soon: the token is looked at every few milliseconds.");
    }

    void AChartThatCannotBeMeasuredSaysWhy()
    {
        const ParameterFile file;
        const JudgementWindows windows = OsuTaikoWindows(7.0);
        const ChartInput chart{"Taiko", Pattern("ddk dkk d", 4, 90.0)};
        Check(CheckMeasurable({chart, windows, file}) == MeasureEnd::Measured, "A chart in order with usable numbers.");

        ChartInput other = chart;
        other.mode = "Mania";
        Check(MeasureGoals({other, windows, file}).end == MeasureEnd::OtherMode, "Another mode is not measured.");
        Check(MeasureStyleGraph({other, windows, file}, PlayStyles().front(), {}).end == MeasureEnd::OtherMode, "Nor its graphs.");

        ChartInput unordered = chart;
        std::swap(unordered.notes[1], unordered.notes[3]);
        Check(MeasureGoals({unordered, windows, file}).end == MeasureEnd::NotesOutOfOrder, "Notes out of order are not measured.");
        ChartInput together = chart;
        together.notes[1].time = together.notes[0].time;
        Check(CheckMeasurable({together, windows, file}) == MeasureEnd::Measured, "Notes at one time are in order.");

        ParameterFile unusable;
        unusable.goal.steepness = 0.0;
        Check(!AreUsable(unusable) && AreUsable(file), "Numbers set by hand may be unusable; the defaults are not.");
        const auto refused = MeasureGoals({chart, windows, unusable});
        Check(refused.end == MeasureEnd::UnusableNumbers, "Unusable numbers are not measured with.");
        Check(refused.goals.withBuzz.empty(), "And nothing is returned for them.");

        // The text of the numbers names what a value was measured by.
        const auto text = SettingsText(file);
        std::istringstream again(text);
        const auto back = ReadParameters(again);
        Check(back.problems.empty(), "The text of the numbers reads as a parameter file.");
        Check(SettingsText(back) == text, "And reads back to the same text.");
        ParameterFile changed;
        changed.parameters.offHandFactor += 0.01;
        Check(SettingsText(changed) != text, "Another number is another text.");
        Check(text.find("double_stroke_beat_times = 2\n") != std::string::npos, "One name and its value per line.");
    }

    void LevelsFollowACurveThroughTwoPoints()
    {
        const auto levels = ScaleFor(LevelParameters{});
        CheckNear(levels.LevelOf(166.0), 50.0, 1e-9, "A difficulty of 166 is level 50");
        CheckNear(levels.LevelOf(250.0), 70.0, 1e-9, "A difficulty of 250 is level 70");
        CheckNear(levels.LevelOf(0.0), 0.0, 1e-12, "No difficulty is level 0");
        CheckNear(levels.scale, 146.32, 0.01, "The scale of the default curve");
        CheckNear(levels.bend, 407.50, 0.01, "The bend of the default curve");
        // The same shape as osu!'s star rating: one more level asks for less and less more of the difficulty times.
        double before = 0.0, step = 1e9;
        for (double difficulty = 50.0; difficulty <= 1000.0; difficulty += 50.0)
        {
            const double level = levels.LevelOf(difficulty);
            Check(level > before && level - before < step, "The curve rises and bends down at " + std::to_string(difficulty));
            step = level - before;
            before = level;
        }
        Check(std::isinf(levels.LevelOf(std::numeric_limits<double>::infinity())), "A goal out of reach has no level.");

        const LevelParameters other{.lowDifficulty = 100.0, .lowLevel = 30.0, .highDifficulty = 300.0, .highLevel = 60.0};
        Check(AreUsable(other), "Another pair of points that bends down can be used.");
        CheckNear(ScaleFor(other).LevelOf(100.0), 30.0, 1e-9, "Its curve goes through the first");
        CheckNear(ScaleFor(other).LevelOf(300.0), 60.0, 1e-9, "And through the second");

        const std::vector<LevelParameters> unusable{
            {.lowDifficulty = 166.0, .lowLevel = 50.0, .highDifficulty = 250.0, .highLevel = 100.0}, // bends up
            {.lowDifficulty = 166.0, .lowLevel = 50.0, .highDifficulty = 332.0, .highLevel = 100.0}, // a straight line
            {.lowDifficulty = 250.0, .lowLevel = 50.0, .highDifficulty = 166.0, .highLevel = 70.0},
            {.lowDifficulty = 166.0, .lowLevel = 70.0, .highDifficulty = 250.0, .highLevel = 50.0},
            {.lowDifficulty = 0.0, .lowLevel = 50.0, .highDifficulty = 250.0, .highLevel = 70.0},
            {.lowDifficulty = 166.0, .lowLevel = 0.0, .highDifficulty = 250.0, .highLevel = 70.0},
        };
        for (const auto &parameters : unusable)
            Check(!AreUsable(parameters), "No curve through " + std::to_string(parameters.highLevel) + " at " +
                                              std::to_string(parameters.highDifficulty));

        std::istringstream text("level_high = 75\nlevel_low_difficulty = 150\n");
        const auto file = ReadParameters(text);
        Check(file.problems.empty(), "The level numbers are read from the file.");
        CheckNear(ScaleFor(file.level).LevelOf(250.0), 75.0, 1e-9, "The changed level");
        CheckNear(ScaleFor(file.level).LevelOf(150.0), 50.0, 1e-9, "At the changed difficulty");
        std::istringstream bad("level_high = 100\n");
        const auto fallen = ReadParameters(bad);
        Check(fallen.problems.size() == 1, "Levels no curve goes through are a problem.");
        CheckNear(fallen.level.highLevel, 70.0, 1e-12, "And the defaults are used");

        std::istringstream stars("star_scale = 6\nstar_bend = 120\n");
        const auto starFile = ReadParameters(stars);
        Check(starFile.problems.empty(), "The numbers of the star-like value are read from the file.");
        CheckNear(starFile.stars.LevelOf(240.0), 6.0 * std::log(3.0), 1e-12, "The changed star-like value");
        std::istringstream noStars("star_bend = 0\n");
        const auto fallenStars = ReadParameters(noStars);
        Check(fallenStars.problems.size() == 1, "A bend of 0 is a problem.");
        CheckNear(fallenStars.stars.bend, 109.0, 1e-12, "And the default curve is used");
        CheckNear(DefaultStarScale.LevelOf(0.0), 0.0, 1e-12, "No difficulty is 0 stars");
    }
} // namespace

TestList GoalTests()
{
    return {
        {"AHitOverOnesSkillIsFailedFarMoreOften", AHitOverOnesSkillIsFailedFarMoreOften},
        {"HittingEveryHitAsksMoreTheMoreHardHitsThereAre", HittingEveryHitAsksMoreTheMoreHardHitsThereAre},
        {"TheAccuracyGoalLeavesOutAFewHardHits", TheAccuracyGoalLeavesOutAFewHardHits},
        {"TheClearFollowsTheGauge", TheClearFollowsTheGauge},
        {"GoalsWithoutHitsAreZero", GoalsWithoutHitsAreZero},
        {"LongChartsAreMeasuredQuickly", LongChartsAreMeasuredQuickly},
        {"GoalNumbersAreReadFromTheFile", GoalNumbersAreReadFromTheFile},
        {"EachGoalTakesTheEasiestMashItAllows", EachGoalTakesTheEasiestMashItAllows},
        {"TheGraphsOfOneWayOfPlayingAreMeasuredApart", TheGraphsOfOneWayOfPlayingAreMeasuredApart},
        {"AMeasurementEndsWhenToldToStop", AMeasurementEndsWhenToldToStop},
        {"AChartThatCannotBeMeasuredSaysWhy", AChartThatCannotBeMeasuredSaysWhy},
        {"LevelsFollowACurveThroughTwoPoints", LevelsFollowACurveThroughTwoPoints},
    };
}
