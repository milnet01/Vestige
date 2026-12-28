// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_workbench_actions.cpp
/// @brief 3D_E-1705, 3D_E-1707: the Workbench's Fit, Validate, Undo and Export
///        keep the program running and the user's values and history whole.
#include "fit_history.h"
#include "test_helpers.h"
#include "workbench.h"

#include "utils/atomic_write.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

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

    std::vector<DataPoint>& data() { return workbench.m_dataPoints; }
    std::map<std::string, float>& coefficients() { return workbench.m_coefficients; }
    float& trainRatio() { return workbench.m_trainRatio; }
    const std::string& status() const { return workbench.m_statusMessage; }
    bool hasFit() const { return workbench.m_hasFitResult; }
    bool hasValidation() const { return workbench.m_hasValidation; }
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
    m_bench.select("beer_lambert");  // what applying a preset does
    ASSERT_NE(m_bench.coefficients()["alpha"], 0.75f);
    m_bench.undo();
    EXPECT_EQ(m_bench.coefficients()["alpha"], 0.75f);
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
