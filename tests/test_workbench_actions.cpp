// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_workbench_actions.cpp
/// @brief 3D_E-1119, 3D_E-1705, 3D_E-1707: the Workbench's Fit, Validate, Undo and Export
///        keep the program running and the user's values and history whole.
#include "benchmark.h"
#include "fit_history.h"
#include "imgui_panel_helpers.h"
#include "test_helpers.h"
#include "workbench.h"

#include "formula/codegen_cpp.h"
#include "utils/atomic_write.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Vestige
{

/// The Workbench's own actions and state, without a window.
struct WorkbenchTestAccess
{
    Workbench workbench;

    void select(const std::string& name) { workbench.selectFormula(name); }
    void generateData() { workbench.generateSyntheticData(); }
    void fit() { workbench.runFit(); }
    void validate() { workbench.runValidation(); }
    void undo() { workbench.undo(); }
    void redo() { workbench.redo(); }
    void exportTo(const std::string& path) { workbench.exportFormula(path); }
    void importCsv(const std::string& path) { workbench.importCsv(path); }
    void applyPreset(const FormulaPreset& preset) { workbench.applyPresetToLibrary(preset); }
    void openFileDialog() { workbench.openFileDialog(); }
    void openLibrary(const std::string& path) { workbench.openLibrary(path); }
    void openLibraryDialog() { workbench.openLibraryDialog(); }
    void pollFileDialog() { workbench.pollFileDialog(); }
    bool dialogIsOpen() const { return workbench.m_fileDialogJob.isRunning(); }
    void drawMenuBar() { workbench.renderMenuBar(); }
    void drawQuestions() { workbench.renderQuestions(); }
    void requestQuit() { workbench.requestQuit(); }
    std::string unsavedWork() const { return workbench.listUnsavedWork(); }
    bool importEquation(const std::string& text)
    {
        Workbench::PySREquation equation;
        equation.equation = text;
        return workbench.importPySREquationAsLibrary(equation);
    }
    bool quitRequested() const { return workbench.quitRequested(); }
    std::uint64_t dataRevision() const { return workbench.m_dataPoints.revision(); }
    void copyAsCpp() { workbench.copyFormulaAs(Workbench::CodeLanguage::CPP); }
    void copyAsGlsl() { workbench.copyFormulaAs(Workbench::CodeLanguage::GLSL); }
    FormulaLibrary& library() { return workbench.m_library; }
    void drawDataTable() { workbench.renderDataEditor(); }

    std::vector<DataPoint>& data() { return workbench.m_dataPoints.edit(); }
    std::map<std::string, float>& coefficients() { return workbench.m_coefficients; }
    float& trainRatio() { return workbench.m_trainRatio; }
    const std::string& status() const { return workbench.m_statusMessage; }
    bool hasFit() const { return workbench.m_hasFitResult; }
    bool hasValidation() const { return workbench.m_hasValidation; }
    /// The convergence chart: iteration and R-squared of each point.
    std::vector<std::pair<int, float>> convergence() const
    {
        std::vector<std::pair<int, float>> points;
        for (const auto& point : workbench.m_convergenceHistory)
            points.emplace_back(point.iteration, point.residual);
        return points;
    }
    const FitResult& fitResult() const { return workbench.m_fitResult; }
    const FitResult& testResult() const { return workbench.m_testResult; }
    const FitResult& trainResult() const { return workbench.m_trainResult; }
    CoeffBound& bound(const std::string& name) { return workbench.m_coeffBounds[name]; }
    FitEmphasis& emphasis() { return workbench.m_fitEmphasis; }
    std::string& plotVariable() { return workbench.m_plotVariable; }
    /// The points of the fitted curve as the plot draws them.
    std::vector<std::pair<float, float>> curve() const
    {
        std::vector<std::pair<float, float>> points;
        for (size_t i = 0; i < workbench.m_curveX.size(); ++i)
            points.emplace_back(workbench.m_curveX[i], workbench.m_curveY[i]);
        return points;
    }
    void takePySRResult(const CapturedDriverOutput& result) { workbench.takePySRResult(result); }
    const std::string& pysrError() const { return workbench.m_pysrError; }
    /// The complexities of the discovered equations, sorted by a column.
    std::vector<int> pysrOrder(int column, bool ascending)
    {
        workbench.sortPySREquations(column, ascending);
        std::vector<int> order;
        for (const auto& equation : workbench.m_pysrEquations)
            order.push_back(equation.complexity);
        return order;
    }
    const std::string& curveHeldInputs() const { return workbench.m_curveHeldInputs; }
    /// Samples the curve of @a formula with @a count values of each input.
    void sampleReference(const std::string& formula, int count)
    {
        workbench.m_referenceFormula = formula;
        workbench.m_referenceSweeps.clear();
        workbench.m_syntheticCount = count;
        workbench.sampleReferenceCurve();
    }
    size_t undoSteps() const { return workbench.m_undoStack.size(); }
};

} // namespace Vestige

using namespace Vestige;

namespace
{

const char* const HISTORY_FILE = ".fit_history.json";

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// Eight rows whose columns are named by @a header; the last is the observed one.
void writeCsv(const std::string& path, const std::string& header)
{
    std::ofstream out(path);
    out << header << '\n';
    const auto columns = std::count(header.begin(), header.end(), ',') + 1;
    for (int row = 1; row <= 8; ++row)
    {
        for (long c = 0; c < columns; ++c)
            out << (c > 0 ? "," : "") << static_cast<float>(row) * 0.25f + static_cast<float>(c);
        out << '\n';
    }
}

/// Runs in an empty folder: the Workbench keeps its history in the current one.
class WorkbenchActions : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_before = std::filesystem::current_path();
        std::filesystem::current_path(m_folder.path());
    }

    void TearDown() override
    {
        AtomicWrite::TestHooks::clearForcedFailure();
        std::filesystem::current_path(m_before);
    }

    nlohmann::json exportedCoefficients(const std::string& path)
    {
        return nlohmann::json::parse(readFile(path)).at(0).at("coefficients");
    }

    /// Data that beer_lambert fits exactly with this alpha.
    void loadDecay(float alpha)
    {
        for (int i = 0; i < 20; ++i)
        {
            const float depth = 0.25f * static_cast<float>(i);
            m_bench.data().push_back({{{"I0", 1.0f}, {"depth", depth}}, std::exp(-alpha * depth)});
        }
    }

    Testing::ScopedTempDir m_folder{"workbench_actions"};
    std::filesystem::path m_before;
    WorkbenchTestAccess m_bench;
};

} // namespace

TEST_F(WorkbenchActions, FitWithTooFewPointsShowsTheReason)
{
    m_bench.select("gerstner_wave");
    m_bench.generateData();
    m_bench.data().resize(1);
    ASSERT_GT(m_bench.coefficients().size(), 1u);

    m_bench.fit();

    EXPECT_FALSE(m_bench.hasFit());
    EXPECT_NE(m_bench.status().find("Insufficient data"), std::string::npos) << m_bench.status();
    EXPECT_EQ(m_bench.undoSteps(), 0u) << "nothing changed, so there is nothing to undo";
}

TEST_F(WorkbenchActions, AFitThatCouldNotRunDoesNotShowTheOneBefore)
{
    m_bench.select("gerstner_wave");
    m_bench.generateData();
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());

    m_bench.data().resize(1);
    m_bench.fit();
    EXPECT_FALSE(m_bench.hasFit());
}

TEST_F(WorkbenchActions, TheConvergenceChartEndsWhereTheFitEnded_1198)
{
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());
    ASSERT_TRUE(m_bench.fitResult().converged);
    ASSERT_GT(m_bench.fitResult().iterations, 2) << "too short a fit for earlier points";

    // Each point costs one fit of that many iterations, so a point past the
    // iteration the fit ended on repeats the whole fit for nothing.
    const auto chart = m_bench.convergence();
    ASSERT_GT(chart.size(), 2u);
    EXPECT_EQ(chart.back().first, m_bench.fitResult().iterations + 1);
    EXPECT_EQ(chart.back().second, m_bench.fitResult().rSquared);
    for (size_t i = 1; i < chart.size(); ++i)
        EXPECT_LT(chart[i - 1].first, chart[i].first);
}

TEST_F(WorkbenchActions, ValidationWithTooFewTrainingPointsShowsTheReason)
{
    m_bench.select("gerstner_wave");
    m_bench.generateData();
    m_bench.data().resize(4);
    m_bench.trainRatio() = 0.5f;
    ASSERT_GT(m_bench.coefficients().size(), 2u);

    m_bench.validate();

    EXPECT_FALSE(m_bench.hasValidation());
    EXPECT_NE(m_bench.status().find("Insufficient data"), std::string::npos) << m_bench.status();
}

TEST_F(WorkbenchActions, UndoAndRedoDoNothingAfterAnotherFormulaIsSelected)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    m_bench.fit();
    m_bench.undo();  // one step left to undo, one to redo

    m_bench.select("gerstner_wave");
    const std::map<std::string, float> gerstner = m_bench.coefficients();
    m_bench.undo();
    EXPECT_EQ(m_bench.coefficients(), gerstner);
    m_bench.redo();
    EXPECT_EQ(m_bench.coefficients(), gerstner);
}

TEST_F(WorkbenchActions, UndoStillWorksWhenTheSameFormulaIsSelectedAgain)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.coefficients()["alpha"] = 0.75f;
    m_bench.fit();
    m_bench.select("beer_lambert");
    ASSERT_NE(m_bench.coefficients()["alpha"], 0.75f);
    m_bench.undo();
    EXPECT_EQ(m_bench.coefficients()["alpha"], 0.75f);
}

namespace
{

FormulaPreset presetFor(const std::string& formula, const std::string& coefficient, float value)
{
    FormulaPreset preset;
    preset.name = "test_preset";
    preset.displayName = "Test preset";
    preset.overrides.push_back({formula, {{coefficient, value}}, ""});
    return preset;
}

} // namespace

TEST_F(WorkbenchActions, AFitOfOtherValuesDoesNotOutliveAPreset_1299)
{
    m_bench.select("gerstner_wave");
    m_bench.generateData();
    m_bench.fit();
    m_bench.validate();
    m_bench.applyPreset(presetFor("beer_lambert", "alpha", 0.5f));
    EXPECT_TRUE(m_bench.hasFit()) << "the preset did not touch the fitted formula";

    m_bench.applyPreset(presetFor("gerstner_wave", "amplitude", 3.25f));
    EXPECT_FALSE(m_bench.hasFit());
    EXPECT_FALSE(m_bench.hasValidation());
    EXPECT_TRUE(m_bench.convergence().empty());
    m_bench.exportTo("out.json");
    EXPECT_EQ(exportedCoefficients("out.json").at("amplitude").get<float>(), 3.25f);
}

TEST_F(WorkbenchActions, APresetTheLibraryRefusesLeavesTheFit_1299)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    const auto before = m_bench.coefficients();
    FormulaPreset preset = presetFor("beer_lambert", "alpha", 9.0f);
    preset.overrides[0].coefficients["depth"] = 1.0f;  // the name of an input
    m_bench.applyPreset(preset);
    EXPECT_TRUE(m_bench.hasFit());
    EXPECT_EQ(m_bench.coefficients(), before);
}

TEST_F(WorkbenchActions, UndoTakesAPresetBackOutOfTheLibrary_1299)
{
    writeCsv("points.csv", "I0,depth,seen");
    m_bench.select("beer_lambert");
    const float alpha = m_bench.library().findByName("beer_lambert")->coefficients.at("alpha");
    const float amplitude = m_bench.library().findByName("gerstner_wave")->coefficients.at("amplitude");
    const std::string source = m_bench.library().findByName("beer_lambert")->source;
    FormulaPreset preset = presetFor("beer_lambert", "alpha", 9.0f);
    preset.overrides.push_back({"gerstner_wave", {{"amplitude", 3.25f}}, ""});
    m_bench.applyPreset(preset);
    const auto inLibrary = [this](const char* formula, const char* coefficient)
    { return m_bench.library().findByName(formula)->coefficients.at(coefficient); };
    ASSERT_EQ(inLibrary("beer_lambert", "alpha"), 9.0f);

    m_bench.undo();
    EXPECT_EQ(inLibrary("beer_lambert", "alpha"), alpha);
    EXPECT_EQ(inLibrary("gerstner_wave", "amplitude"), amplitude) << "the formulas not on screen too";
    EXPECT_EQ(m_bench.library().findByName("beer_lambert")->source, source);
    // With no history that matches, an import shows the library's values.
    m_bench.importCsv("points.csv");
    EXPECT_EQ(m_bench.coefficients().at("alpha"), alpha);

    m_bench.redo();
    EXPECT_EQ(inLibrary("beer_lambert", "alpha"), 9.0f);
    EXPECT_EQ(inLibrary("gerstner_wave", "amplitude"), 3.25f);
    EXPECT_EQ(m_bench.coefficients().at("alpha"), 9.0f);
    m_bench.undo();
    EXPECT_EQ(inLibrary("beer_lambert", "alpha"), alpha);
}

TEST_F(WorkbenchActions, ApplyingAPresetKeepsTheLoadedData_1134)
{
    m_bench.select("gerstner_wave");
    m_bench.generateData();
    m_bench.fit();
    const size_t points = m_bench.data().size();
    ASSERT_GT(points, 0u);
    ASSERT_TRUE(m_bench.hasFit());
    m_bench.coefficients()["k"] = 42.0f;  // edited, and not in the preset

    m_bench.applyPreset(presetFor("gerstner_wave", "amplitude", 3.25f));

    EXPECT_EQ(m_bench.data().size(), points);
    EXPECT_EQ(m_bench.coefficients().at("amplitude"), 3.25f);
    EXPECT_EQ(m_bench.coefficients().at("k"), 42.0f);

    m_bench.undo();
    EXPECT_NE(m_bench.coefficients().at("amplitude"), 3.25f);
    EXPECT_EQ(m_bench.data().size(), points);
}

TEST_F(WorkbenchActions, ExportWithoutAFitWritesTheEditedCoefficients)
{
    m_bench.select("gerstner_wave");
    m_bench.coefficients()["amplitude"] = 3.25f;
    m_bench.exportTo("out.json");
    EXPECT_EQ(exportedCoefficients("out.json").at("amplitude").get<float>(), 3.25f);
}

TEST_F(WorkbenchActions, ExportThatCannotBeWrittenKeepsTheOldFile)
{
    std::ofstream("out.json") << "old export";
    m_bench.select("beer_lambert");
    AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::TempWriteFailed);
    m_bench.exportTo("out.json");
    EXPECT_EQ(readFile("out.json"), "old export");
    EXPECT_NE(m_bench.status().find("Cannot write"), std::string::npos) << m_bench.status();
}

TEST_F(WorkbenchActions, AColumnNameThatIsNotUtf8ExportsAndKeepsTheHistory)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    m_bench.exportTo("first.json");

    for (DataPoint& point : m_bench.data())
        point.variables["temp\xE9rature"] = 1.0f;  // Latin-1, as an old spreadsheet writes it
    EXPECT_NO_THROW(m_bench.exportTo("second.json"));

    FitHistory history(HISTORY_FILE);
    ASSERT_TRUE(history.load());
    EXPECT_EQ(history.entries().size(), 2u);
    EXPECT_TRUE(exportedCoefficients("second.json").contains("alpha"));
}

TEST_F(WorkbenchActions, ExportLeavesAHistoryItCannotReadAsItIs)
{
    for (const std::string damaged : {"{\"entries\": [", "{\"schema_version\": 99, \"entries\": []}"})
    {
        std::ofstream(HISTORY_FILE) << damaged;
        m_bench.select("beer_lambert");
        m_bench.generateData();
        m_bench.fit();
        m_bench.exportTo("out.json");
        EXPECT_EQ(readFile(HISTORY_FILE), damaged);
        EXPECT_NE(m_bench.status().find("history"), std::string::npos) << m_bench.status();
    }
}

TEST_F(WorkbenchActions, ACsvWithoutTheFormulasColumnsShowsAnErrorInsteadOfFitting_1119)
{
    writeCsv("wrong.csv", "I0,distance,seen");
    m_bench.select("beer_lambert");
    m_bench.importCsv("wrong.csv");
    ASSERT_EQ(m_bench.data().size(), 8u);
    EXPECT_NE(m_bench.status().find("'depth'"), std::string::npos) << m_bench.status();
    EXPECT_EQ(m_bench.status().find("'I0'"), std::string::npos) << m_bench.status();

    EXPECT_NO_THROW(m_bench.fit());
    EXPECT_FALSE(m_bench.hasFit());
    EXPECT_NE(m_bench.status().find("Fit could not run"), std::string::npos) << m_bench.status();
    EXPECT_NE(m_bench.status().find("'depth'"), std::string::npos) << m_bench.status();

    EXPECT_NO_THROW(m_bench.validate());
    EXPECT_FALSE(m_bench.hasValidation());
    EXPECT_NE(m_bench.status().find("Validation could not run"), std::string::npos)
        << m_bench.status();
}

TEST_F(WorkbenchActions, AddingACsvWithoutTheFormulasColumnsAfterAFitKeepsRunning_1119)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());

    // It has the column the plot sweeps, so the fitted curve would be evaluated on it.
    writeCsv("half.csv", "I0,seen");
    EXPECT_NO_THROW(m_bench.importCsv("half.csv"));
    EXPECT_FALSE(m_bench.hasFit());
    EXPECT_NO_THROW(m_bench.validate());
    EXPECT_FALSE(m_bench.hasValidation());
}

TEST_F(WorkbenchActions, ShowingTheDataTableDoesNotFillInMissingColumns_1119)
{
    writeCsv("wrong.csv", "I0,distance,seen");
    m_bench.select("beer_lambert");
    m_bench.importCsv("wrong.csv");
    {
        Vestige::Test::PanelDriver panel([this] { m_bench.drawDataTable(); });
        panel.frames(3);
    }
    EXPECT_EQ(m_bench.data()[0].variables.count("depth"), 0u);
    m_bench.fit();
    EXPECT_FALSE(m_bench.hasFit()) << m_bench.status();
}

TEST_F(WorkbenchActions, TheDataTableDrawsOnlyTheRowsInView_1215)
{
    m_bench.select("beer_lambert");
    DataPoint point;
    point.variables = {{"I0", 1.0f}, {"depth", 2.0f}};
    m_bench.data().assign(5000, point);

    Vestige::Test::PanelDriver panel([this] { m_bench.drawDataTable(); });
    panel.frames(3);

    int drawnRows = 0;
    for (const ImGuiListClipperData& used : ImGui::GetCurrentContext()->ClipperTempData)
        for (const ImGuiListClipperRange& range : used.Ranges)
            drawnRows += range.Max - range.Min;
    EXPECT_GT(drawnRows, 0) << "the table draws every row it has";
    EXPECT_LT(drawnRows, 100);
}

namespace
{

/// The id of the observed value of one row in the data table last drawn.
ImGuiID observedCellId(int row)
{
    ImGuiTable* table = nullptr;
    for (int i = 0; i < ImGui::GetCurrentContext()->Tables.GetMapSize(); ++i)
        if (ImGuiTable* candidate = ImGui::GetCurrentContext()->Tables.TryGetMapData(i))
            table = candidate;
    return table ? ImHashStr("##observed", 0, ImHashData(&row, sizeof(row), table->ID)) : 0;
}

} // namespace

TEST_F(WorkbenchActions, ACellOfTheDataTableCanBeEdited_1215)
{
    m_bench.select("beer_lambert");
    DataPoint point;
    point.variables = {{"I0", 1.0f}, {"depth", 2.0f}};
    m_bench.data().assign(3, point);

    Vestige::Test::PanelDriver panel([this] { m_bench.drawDataTable(); });
    panel.frames(3);
    EXPECT_EQ(m_bench.unsavedWork(), "");
    ASSERT_TRUE(panel.type(observedCellId(1), "7.5"));

    EXPECT_NE(m_bench.unsavedWork().find("data points"), std::string::npos);
    EXPECT_FLOAT_EQ(m_bench.data()[1].observed, 7.5f);
    EXPECT_FLOAT_EQ(m_bench.data()[0].observed, 0.0f);
}

TEST_F(WorkbenchActions, OnlyAChangeOfTheDataRaisesItsRevision_1299)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    const std::uint64_t generated = m_bench.dataRevision();
    m_bench.fit();
    m_bench.validate();
    {
        Vestige::Test::PanelDriver panel([this] { m_bench.drawDataTable(); });
        panel.frames(3);
    }
    EXPECT_EQ(m_bench.dataRevision(), generated) << "the plot would be rebuilt for nothing";

    writeCsv("more.csv", "I0,depth,seen");
    m_bench.importCsv("more.csv");
    EXPECT_NE(m_bench.dataRevision(), generated) << "the plot would not show the new rows";
}

namespace
{

const char* const QUIT_BOX = "Quit the Workbench?";

/// Draws the menu bar and the questions, and picks Quit in the File menu.
void pickQuit(Vestige::Test::PanelDriver& panel, WorkbenchTestAccess& bench)
{
    panel.frames(3);
    ImGuiWindow* window = ImGui::FindWindowByName("Menu");
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(panel.click(ImHashStr("File", 0, window->GetID("##MenuBar"))));
    ImGuiWindow* menu = nullptr;
    for (ImGuiWindow* open : ImGui::GetCurrentContext()->Windows)
        if (open->Active && (open->Flags & ImGuiWindowFlags_ChildMenu || open->Flags & ImGuiWindowFlags_Popup))
            menu = open;
    ASSERT_NE(menu, nullptr) << "the File menu did not open";
    EXPECT_FALSE(bench.quitRequested());
    // Straight to the last entry: panel.click() sweeps over the menu bar, and
    // hovering another menu there closes this one.
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(menu->Pos.x + 20.0f,
                        menu->Pos.y + menu->Size.y - menu->WindowPadding.y - ImGui::GetFontSize() / 2.0f);
    panel.frames(3);
    ASSERT_EQ(ImGui::GetHoveredID(), menu->GetID("Quit"));
    io.AddMouseButtonEvent(0, true);
    panel.frames();
    io.AddMouseButtonEvent(0, false);
    panel.frames(3);
}

std::function<void()> menuAndQuestions(WorkbenchTestAccess& bench)
{
    return [&bench]
    {
        ImGui::Begin("Menu", nullptr, ImGuiWindowFlags_MenuBar);
        bench.drawMenuBar();
        ImGui::End();
        bench.drawQuestions();
    };
}

} // namespace

TEST_F(WorkbenchActions, QuitWithNothingToLoseClosesAtOnce_1299)
{
    writeCsv("points.csv", "I0,depth,seen");
    m_bench.select("beer_lambert");
    m_bench.importCsv("points.csv");  // the file still holds these
    Vestige::Test::PanelDriver panel(menuAndQuestions(m_bench));
    ASSERT_NO_FATAL_FAILURE(pickQuit(panel, m_bench));
    EXPECT_TRUE(m_bench.quitRequested());
}

TEST_F(WorkbenchActions, QuitWithAnUnexportedFitAsksFirst_1299)
{
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    Vestige::Test::PanelDriver panel(menuAndQuestions(m_bench));
    ASSERT_NO_FATAL_FAILURE(pickQuit(panel, m_bench));
    EXPECT_FALSE(m_bench.quitRequested()) << "the fit was thrown away";
    ASSERT_TRUE(ImGui::IsPopupOpen(QUIT_BOX, ImGuiPopupFlags_AnyPopupId));

    // Enter gives the default answer: go on working.
    panel.press(ImGuiKey_Enter);
    EXPECT_FALSE(m_bench.quitRequested());
    EXPECT_FALSE(ImGui::IsPopupOpen(QUIT_BOX, ImGuiPopupFlags_AnyPopupId));
    EXPECT_TRUE(m_bench.hasFit());

    m_bench.requestQuit();  // as closing the window does
    panel.frames(3);
    EXPECT_FALSE(m_bench.quitRequested());
    panel.press(ImGuiKey_Escape);
    panel.frames(3);
    EXPECT_FALSE(m_bench.quitRequested());
    EXPECT_FALSE(ImGui::IsPopupOpen(QUIT_BOX, ImGuiPopupFlags_AnyPopupId));

    m_bench.requestQuit();
    panel.frames(3);
    ASSERT_TRUE(panel.click(panel.idIn(QUIT_BOX, "Quit and lose it")));
    EXPECT_TRUE(m_bench.quitRequested());
}

TEST_F(WorkbenchActions, UnsavedWorkIsWhatNoFileHolds_1299)
{
    EXPECT_EQ(m_bench.unsavedWork(), "");
    m_bench.select("beer_lambert");
    EXPECT_EQ(m_bench.unsavedWork(), "");
    m_bench.coefficients()["alpha"] = 0.75f;
    EXPECT_NE(m_bench.unsavedWork().find("coefficients"), std::string::npos);
    m_bench.exportTo("edited.json");
    EXPECT_EQ(m_bench.unsavedWork(), "");

    m_bench.generateData();
    EXPECT_EQ(m_bench.unsavedWork(), "");
    m_bench.fit();
    EXPECT_NE(m_bench.unsavedWork().find("fit of 'beer_lambert'"), std::string::npos);
    m_bench.exportTo("fitted.json");
    EXPECT_EQ(m_bench.unsavedWork(), "");

    ASSERT_TRUE(m_bench.importEquation("2.5 * x"));
    EXPECT_NE(m_bench.unsavedWork().find("imported formula 'pysr_"), std::string::npos);
}

namespace
{

/// Puts stand-ins for kdialog and zenity first on PATH while it lives.
class FakeDialogs
{
public:
    FakeDialogs(const std::string& kdialog, const std::string& zenity)
        : m_oldPath(std::getenv("PATH") ? std::getenv("PATH") : "")
    {
        std::filesystem::create_directory("fakebin");
        writeProgram("fakebin/kdialog", kdialog);
        writeProgram("fakebin/zenity", zenity);
        const std::string path = std::filesystem::absolute("fakebin").string() + ":" + m_oldPath;
        ::setenv("PATH", path.c_str(), 1);
    }
    ~FakeDialogs() { ::setenv("PATH", m_oldPath.c_str(), 1); }
    FakeDialogs(const FakeDialogs&) = delete;
    FakeDialogs& operator=(const FakeDialogs&) = delete;

private:
    static void writeProgram(const std::string& path, const std::string& body)
    {
        std::ofstream(path) << "#!/bin/sh\n" << body << "\n";
        std::filesystem::permissions(path, std::filesystem::perms::owner_all);
    }
    std::string m_oldPath;
};

/// Runs the frames that wait for the dialog; false when it stays open.
bool waitForDialog(WorkbenchTestAccess& bench)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (bench.dialogIsOpen() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const bool closed = !bench.dialogIsOpen();
    bench.pollFileDialog();
    return closed;
}

} // namespace

TEST_F(WorkbenchActions, TheFileDialogDoesNotHoldTheWindow_1299)
{
    writeCsv("picked.csv", "I0,depth,seen");
    // The dialog stays open until the test, back from openFileDialog, closes it.
    const FakeDialogs dialogs("n=0; while [ ! -e close ] && [ $n -lt 200 ]; do sleep 0.05; n=$((n+1)); done;"
                              " echo picked.csv", "exit 1");
    m_bench.select("beer_lambert");
    m_bench.openFileDialog();
    EXPECT_TRUE(m_bench.dialogIsOpen()) << "the call waited for the dialog to close";
    m_bench.pollFileDialog();
    EXPECT_TRUE(m_bench.data().empty());

    std::ofstream("close") << "x";
    ASSERT_TRUE(waitForDialog(m_bench));
    EXPECT_EQ(m_bench.data().size(), 8u) << m_bench.status();
}

TEST_F(WorkbenchActions, AFilePickedForAnotherFormulaIsAskedAbout_1299)
{
    writeCsv("picked.csv", "I0,depth,seen");
    const char* const box = "Load into another formula?";
    const FakeDialogs dialogs("echo picked.csv", "exit 1");
    const auto pickAcrossASelection = [this]
    {
        m_bench.select("exponential_fog");
        m_bench.openFileDialog();
        m_bench.select("beer_lambert");
        return waitForDialog(m_bench);
    };
    Vestige::Test::PanelDriver panel([this] { m_bench.drawQuestions(); });
    ASSERT_TRUE(pickAcrossASelection());
    EXPECT_TRUE(m_bench.data().empty()) << "the file went to a formula it was not opened for";
    panel.frames(3);
    ASSERT_TRUE(ImGui::IsPopupOpen(box, ImGuiPopupFlags_AnyPopupId));
    panel.press(ImGuiKey_Enter);
    EXPECT_TRUE(m_bench.data().empty());
    EXPECT_FALSE(ImGui::IsPopupOpen(box, ImGuiPopupFlags_AnyPopupId));

    ASSERT_TRUE(pickAcrossASelection());
    panel.frames(3);
    ASSERT_TRUE(panel.click(panel.idIn(box, "Load into beer_lambert")));
    EXPECT_EQ(m_bench.data().size(), 8u) << m_bench.status();
}

TEST_F(WorkbenchActions, CancellingTheFileDialogOpensNoSecondOne_1300)
{
    const FakeDialogs dialogs("exit 1", "echo opened > second_dialog");
    m_bench.select("beer_lambert");
    m_bench.openFileDialog();
    ASSERT_TRUE(waitForDialog(m_bench));
    EXPECT_FALSE(std::filesystem::exists("second_dialog"));
    EXPECT_TRUE(m_bench.data().empty());
}

TEST_F(WorkbenchActions, TheBenchmarkCanIgnoreTheFitHistoryOfThisFolder_1300)
{
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.fit();
    m_bench.exportTo("out.json");  // the history now holds the values that fit this data

    const std::vector<DataPoint> data = m_bench.data();
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    const auto iterations = [&](bool seedFromHistory)
    {
        for (const BenchmarkEntry& entry : runBenchmark(library, data, seedFromHistory))
            if (entry.formula_name == "beer_lambert")
                return entry.iterations;
        return -1;
    };
    const int seeded = iterations(true);
    std::filesystem::remove(HISTORY_FILE);
    const int withoutFile = iterations(true);
    ASSERT_LT(seeded, withoutFile) << "the history made no difference, so this tests nothing";

    m_bench.exportTo("out.json");
    EXPECT_EQ(iterations(false), withoutFile);
}

TEST_F(WorkbenchActions, CopyAsCodeCopiesWhatTheGeneratorWritesOrSaysWhyNot_1332)
{
    Vestige::Test::PanelDriver panel([] {});  // owns the clipboard
    FormulaDefinition formula;
    formula.name = "two_lines";
    formula.description = "First line\nsecond line";
    formula.inputs = {{"x", FormulaValueType::FLOAT, "", 0.0f}};
    formula.coefficients = {{"a", 1.0f}};
    formula.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("a"), ExprNode::variable("x"));
    FormulaDefinition undeclared = formula.clone();
    undeclared.name = "undeclared";
    undeclared.expressions[QualityTier::FULL] = ExprNode::variable("ghost");
    m_bench.library().registerFormula(formula.clone());
    m_bench.library().registerFormula(std::move(undeclared));

    m_bench.select("two_lines");
    m_bench.coefficients()["a"] = 2.5f;
    formula.coefficients["a"] = 2.5f;
    m_bench.copyAsCpp();
    const std::string copied = ImGui::GetClipboardText();
    EXPECT_EQ(copied, CodegenCpp::generateFunction(formula));
    EXPECT_EQ(copied.find("\nsecond line"), std::string::npos) << "the comment runs into the code";

    m_bench.select("undeclared");
    for (void (WorkbenchTestAccess::*copy)() : {&WorkbenchTestAccess::copyAsCpp, &WorkbenchTestAccess::copyAsGlsl})
    {
        EXPECT_NO_THROW((m_bench.*copy)());
        EXPECT_NE(m_bench.status().find("ghost"), std::string::npos) << m_bench.status();
        EXPECT_EQ(ImGui::GetClipboardText(), copied) << "text that does not compile was copied";
    }
}

TEST_F(WorkbenchActions, ValidationOfVerySmallValuesScoresAMiss_1701)
{
    m_bench.select("stokes_drag");
    for (int i = 1; i <= 20; ++i)
    {
        // Forces near 1e-10 N that jump about, so no viscosity fits them.
        const float velocity = 0.005f * static_cast<float>(i);
        const float force = i % 3 == 0 ? 3e-10f : 1e-11f;
        m_bench.data().push_back({{{"velocity", velocity}, {"radius", 1e-6f}}, force});
    }
    m_bench.validate();
    ASSERT_TRUE(m_bench.hasValidation()) << m_bench.status();
    EXPECT_LT(m_bench.testResult().rSquared, 0.9f);
}

namespace
{

/// A library file with one formula of the user's own and one that stands in
/// for the built-in beer_lambert.
void writeOwnLibrary(const std::string& path)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    FormulaDefinition own = library.findByName("beer_lambert")->clone();
    own.coefficients["alpha"] = 0.75f;
    FormulaDefinition renamed = own.clone();
    renamed.name = "my_decay";
    library.clear();
    library.registerFormula(std::move(own));
    library.registerFormula(std::move(renamed));
    ASSERT_TRUE(library.saveToFile(path));
}

/// Presses a button of the box that asks before a library replaces work; false
/// when no such box shows.
bool answerLibraryQuestion(WorkbenchTestAccess& bench, const char* button)
{
    const char* const box = "Replace your formulas?";
    Vestige::Test::PanelDriver panel([&bench] { bench.drawQuestions(); });
    panel.frames(3);
    return ImGui::IsPopupOpen(box, ImGuiPopupFlags_AnyPopupId) && panel.click(panel.idIn(box, button));
}

} // namespace

TEST_F(WorkbenchActions, AFormulaOfAnOpenedLibraryCanBeFitted_1706)
{
    writeOwnLibrary("own.json");
    const size_t builtins = m_bench.library().count();
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());

    const FakeDialogs dialogs("echo own.json", "exit 1");
    m_bench.openLibraryDialog();
    ASSERT_TRUE(waitForDialog(m_bench));
    ASSERT_TRUE(answerLibraryQuestion(m_bench, "Open and lose it"));
    EXPECT_EQ(m_bench.library().count(), builtins + 1) << m_bench.status();
    // The selected formula is the file's now: its values show, the data stay.
    EXPECT_EQ(m_bench.coefficients().at("alpha"), 0.75f);
    EXPECT_FALSE(m_bench.hasFit()) << "a fit of the formula that was replaced";
    EXPECT_EQ(m_bench.data().size(), 20u);

    m_bench.select("my_decay");
    loadDecay(0.9f);
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit()) << m_bench.status();
    EXPECT_NEAR(m_bench.fitResult().coefficients.at("alpha"), 0.9f, 1e-3f);
}

TEST_F(WorkbenchActions, ALibraryThatWouldReplaceUnsavedWorkIsAskedAboutFirst_1706)
{
    writeOwnLibrary("own.json");
    const size_t builtins = m_bench.library().count();
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());
    const auto fitted = m_bench.coefficients();
    const size_t steps = m_bench.undoSteps();
    ASSERT_GT(steps, 0u);

    m_bench.openLibrary("own.json");
    EXPECT_TRUE(m_bench.hasFit()) << "the fit was thrown away before the question";
    ASSERT_TRUE(answerLibraryQuestion(m_bench, "Cancel"));
    EXPECT_TRUE(m_bench.hasFit());
    EXPECT_EQ(m_bench.coefficients(), fitted);
    EXPECT_EQ(m_bench.undoSteps(), steps);
    EXPECT_EQ(m_bench.library().count(), builtins);

    // Values typed by hand are asked about too; exported ones are not.
    m_bench.select("beer_lambert");
    m_bench.coefficients()["alpha"] = 0.6f;
    m_bench.openLibrary("own.json");
    EXPECT_EQ(m_bench.coefficients().at("alpha"), 0.6f);
    ASSERT_TRUE(answerLibraryQuestion(m_bench, "Cancel"));
    m_bench.exportTo("mine.json");
    m_bench.openLibrary("own.json");
    EXPECT_EQ(m_bench.coefficients().at("alpha"), 0.75f) << m_bench.status();
}

TEST_F(WorkbenchActions, AnOpenedLibraryKeepsThePlottedAndTheWeightedInput_1850)
{
    writeOwnLibrary("own.json");
    m_bench.select("beer_lambert");  // its first input is I0
    m_bench.plotVariable() = "depth";
    m_bench.emphasis().variable = "depth";
    m_bench.openLibrary("own.json");
    ASSERT_EQ(m_bench.coefficients().at("alpha"), 0.75f) << m_bench.status();
    EXPECT_EQ(m_bench.plotVariable(), "depth");
    EXPECT_EQ(m_bench.emphasis().variable, "depth");

    // An input the new formula does not have cannot stay.
    m_bench.plotVariable() = "gone";
    m_bench.emphasis().variable = "gone";
    m_bench.openLibrary("own.json");
    EXPECT_EQ(m_bench.plotVariable(), "I0");
    EXPECT_EQ(m_bench.emphasis().variable, "I0");
}

TEST_F(WorkbenchActions, AnOpenedLibraryKeepsTheBoundsAndTheUndoStepsItDoesNotTouch_1706)
{
    writeOwnLibrary("own.json");
    m_bench.select("beer_lambert");
    m_bench.bound("alpha") = {0.1f, 0.5f, true};
    m_bench.openLibrary("own.json");
    EXPECT_TRUE(m_bench.bound("alpha").enabled);
    EXPECT_EQ(m_bench.bound("alpha").upper, 0.5f);

    // Another formula is selected: its fit and its undo steps have nothing to
    // do with the file. Only the preset on the replaced formula is forgotten.
    m_bench.select("exponential_fog");
    m_bench.generateData();
    m_bench.coefficients().begin()->second *= 1.5f;
    const auto typed = m_bench.coefficients();
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit()) << m_bench.status();
    ASSERT_EQ(m_bench.undoSteps(), 1u);
    m_bench.applyPreset(presetFor("beer_lambert", "alpha", 9.0f));
    ASSERT_EQ(m_bench.undoSteps(), 2u);
    m_bench.openLibrary("own.json");
    EXPECT_TRUE(m_bench.hasFit()) << m_bench.status();
    EXPECT_EQ(m_bench.undoSteps(), 1u);
    m_bench.undo();
    EXPECT_EQ(m_bench.coefficients(), typed);
    EXPECT_EQ(m_bench.library().findByName("beer_lambert")->coefficients.at("alpha"), 0.75f);
}

TEST_F(WorkbenchActions, ALibraryThatCannotBeReadChangesNothing_1706)
{
    std::ofstream("broken.json") << "[{";
    const size_t builtins = m_bench.library().count();
    m_bench.select("beer_lambert");
    m_bench.generateData();
    m_bench.fit();
    m_bench.openLibrary("broken.json");
    EXPECT_EQ(m_bench.library().count(), builtins);
    EXPECT_TRUE(m_bench.hasFit());
    EXPECT_NE(m_bench.status().find("Could not open the library"), std::string::npos) << m_bench.status();
}

TEST_F(WorkbenchActions, ChangingTheDataDiscardsTheFitMadeOnTheOldData_1708)
{
    writeCsv("points.csv", "I0,depth,seen");
    const std::vector<std::pair<const char*, std::function<void()>>> changes = {
        {"generate", [this] { m_bench.generateData(); }},
        {"import", [this] { m_bench.importCsv("points.csv"); }},
        {"sample", [this] { m_bench.sampleReference("beer_lambert", 5); }}};
    for (const auto& [name, change] : changes)
    {
        SCOPED_TRACE(name);
        m_bench.select("beer_lambert");
        loadDecay(0.9f);
        m_bench.fit();
        m_bench.validate();
        ASSERT_TRUE(m_bench.hasFit());
        ASSERT_TRUE(m_bench.hasValidation());
        change();
        EXPECT_FALSE(m_bench.hasFit());
        EXPECT_FALSE(m_bench.hasValidation());
        EXPECT_TRUE(m_bench.convergence().empty());
        EXPECT_TRUE(m_bench.curve().empty());
        // An export now would have paired the old fit with the new data.
        m_bench.exportTo("out.json");
        EXPECT_FALSE(std::filesystem::exists(HISTORY_FILE));
    }
}

TEST_F(WorkbenchActions, EditingACellDiscardsTheFit_1708)
{
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.data().resize(3);
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());

    Vestige::Test::PanelDriver panel([this] { m_bench.drawDataTable(); });
    panel.frames(3);
    EXPECT_TRUE(m_bench.hasFit()) << "drawing the table is no change";
    ASSERT_TRUE(panel.type(observedCellId(1), "7.5"));
    ASSERT_FLOAT_EQ(m_bench.data()[1].observed, 7.5f);
    EXPECT_FALSE(m_bench.hasFit());
}

TEST_F(WorkbenchActions, ValidationFitsWithTheWeightsAndBoundsOfTheFit_1708)
{
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.bound("alpha") = {0.0f, 0.5f, true};
    m_bench.fit();
    ASSERT_EQ(m_bench.fitResult().coefficients.at("alpha"), 0.5f);
    m_bench.validate();
    ASSERT_TRUE(m_bench.hasValidation());
    EXPECT_EQ(m_bench.trainResult().coefficients.at("alpha"), 0.5f);

    // Two decays in one data set: the weighted region decides which one wins.
    m_bench.select("beer_lambert");
    for (int i = 1; i <= 20; ++i)
    {
        const float depth = 0.25f * static_cast<float>(i);
        const float alpha = i <= 10 ? 0.3f : 0.9f;
        m_bench.data().push_back({{{"I0", 1.0f}, {"depth", depth}}, std::exp(-alpha * depth)});
    }
    m_bench.validate();
    const float plain = m_bench.trainResult().coefficients.at("alpha");
    m_bench.emphasis() = {true, "depth", 2.6f, 5.0f, 1000.0f};
    m_bench.validate();
    EXPECT_GT(m_bench.trainResult().coefficients.at("alpha"), plain + 0.1f);
}

TEST_F(WorkbenchActions, TheCurveIsDrawnThroughDataTakenAtOneMoment_1708)
{
    m_bench.select("gerstner_wave");
    const auto wave = [](float x) { return 0.5f * std::sin(x - 2.0f); };
    for (int i = 0; i <= 12; ++i)
    {
        const float x = 0.5f * static_cast<float>(i);
        m_bench.data().push_back({{{"x", x}, {"t", 2.0f}}, wave(x)});
    }
    m_bench.fit();
    ASSERT_TRUE(m_bench.hasFit());
    ASSERT_FALSE(m_bench.curve().empty());
    for (const auto& [x, y] : m_bench.curve())
        EXPECT_NEAR(y, wave(x), 1e-3f) << "x = " << x;
    EXPECT_EQ(m_bench.curveHeldInputs(), "t = 2");
}

TEST_F(WorkbenchActions, AReferenceCurveWithTooManySamplesIsRefusedAndTheDataStay_1709)
{
    m_bench.select("beer_lambert");
    loadDecay(0.9f);
    m_bench.sampleReference("beer_lambert", 20000);
    EXPECT_EQ(m_bench.data().size(), 20u);
    EXPECT_NE(m_bench.status().find("Lower Sample Count"), std::string::npos) << m_bench.status();
    m_bench.sampleReference("beer_lambert", 400);  // 400 * 400 pairs
    EXPECT_EQ(m_bench.data().size(), 20u);
    m_bench.sampleReference("beer_lambert", 6);
    EXPECT_EQ(m_bench.data().size(), 36u) << m_bench.status();
}

TEST_F(WorkbenchActions, PySREquationsWithoutANumberAreListedLast_1709)
{
    CapturedDriverOutput run;
    run.exit_code = 0;
    run.stdout_text = R"json(```json
{ "equations": [
  { "complexity": 1, "loss": null, "score": null, "equation": "log(x)" },
  { "complexity": 3, "loss": 0.5, "score": 1.25, "equation": "x * 2.0" },
  { "complexity": 5, "loss": 0.1, "score": 0.25, "equation": "x * 2.1" } ] }
```)json";
    m_bench.takePySRResult(run);
    EXPECT_EQ(m_bench.pysrError(), "");
    EXPECT_EQ(m_bench.pysrOrder(1, true), (std::vector<int>{5, 3, 1}));
    EXPECT_EQ(m_bench.pysrOrder(1, false), (std::vector<int>{3, 5, 1}));
    EXPECT_EQ(m_bench.pysrOrder(2, true), (std::vector<int>{5, 3, 1}));
}

TEST_F(WorkbenchActions, PySRResultsThatCannotBeReadAreReported_1709)
{
    CapturedDriverOutput run;
    run.exit_code = 0;
    run.stdout_text = "```json\n{ \"equations\": [ { \"loss\": NaN } ] }\n```\n";
    m_bench.takePySRResult(run);
    EXPECT_NE(m_bench.pysrError().find("could not be read"), std::string::npos) << m_bench.pysrError();
}
