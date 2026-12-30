/// @file workbench.cpp
/// @brief FormulaWorkbench implementation.
#include "workbench.h"
#include "benchmark.h"
#include "fit_history.h"
#include "markdown_render.h"
#include "pysr_parser.h"
#include "workbench_layout.h"
#include "formula/codegen_cpp.h"
#include "formula/codegen_glsl.h"
#include "formula/expression_eval.h"
#include "utils/atomic_write.h"
#include "utils/json_dump.h"

#include <imgui.h>
#include <implot.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#ifdef _WIN32
#include <process.h>   // _getpid
#else
#include <unistd.h>    // getpid
#endif

namespace Vestige
{

namespace
{
/// Process id for unique temp filenames — portable across MSVC and POSIX.
inline long currentPid()
{
#ifdef _WIN32
    return static_cast<long>(_getpid());
#else
    return static_cast<long>(::getpid());
#endif
}

/// Deletes a driver temp file and forgets its name.
void removeTempCsv(std::string& path)
{
    if (!path.empty())
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        path.clear();
    }
}
} // namespace

Workbench::Workbench()
{
    m_library.registerBuiltinTemplates();
    m_presetLibrary.registerBuiltinPresets();
}

// ---------------------------------------------------------------------------
// Main render
// ---------------------------------------------------------------------------

void Workbench::render()
{
    // Set up dockspace over entire viewport
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags windowFlags =
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_MenuBar;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("WorkbenchDockSpace", nullptr, windowFlags);
    ImGui::PopStyleVar(3);

    ImGuiID dockspaceId = ImGui::GetID("WorkbenchDock");
    ensureWorkbenchDefaultLayout(dockspaceId, viewport->WorkSize);  // first launch only
    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f),
                     ImGuiDockNodeFlags_PassthruCentralNode);

    renderMenuBar();
    ImGui::End();

    pollFileDialog();

    // Individual panels
    renderTemplateBrowser();
    renderDataEditor();
    renderFittingControls();
    renderVisualizer();
    renderValidation();
    renderPresetBrowser();
    renderSuggestionsPanel();
    renderPySRPanel();
    renderNodeEditor();
    renderQuestions();

    // Status bar
    if (m_statusTimer > 0.0f)
    {
        m_statusTimer -= ImGui::GetIO().DeltaTime;
        ImGui::SetNextWindowPos(
            ImVec2(viewport->WorkPos.x + 10.0f,
                   viewport->WorkPos.y + viewport->WorkSize.y - 30.0f));
        ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x - 20.0f, 0.0f));
        ImGui::Begin("##StatusBar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::TextUnformatted(m_statusMessage.c_str());
        ImGui::End();
    }

}

// ---------------------------------------------------------------------------
// Menu bar  (Improvement #2: file dialog, #8: batch fit)
// ---------------------------------------------------------------------------

void Workbench::renderMenuBar()
{
    if (ImGui::BeginMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("Import CSV..."))
                openFileDialog();
            if (ImGui::MenuItem("Open Library..."))
                openLibraryDialog();
            if (ImGui::MenuItem("Export Formula..."))
                exportFormula(m_exportPath);
            ImGui::Separator();
            if (ImGui::MenuItem("Batch Fit Category"))
                batchFitCategory();
            ImGui::Separator();
            if (ImGui::MenuItem("Quit"))
                requestQuit();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit"))
        {
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, !m_undoStack.empty()))
                undo();
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !m_redoStack.empty()))
                redo();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View"))
        {
            bool nodeEditorOpen = m_nodeEditorPanel.isOpen();
            if (ImGui::MenuItem("Node Editor", nullptr, &nodeEditorOpen))
            {
                if (nodeEditorOpen) m_nodeEditorPanel.open();
                else                m_nodeEditorPanel.close();
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help"))
        {
            if (ImGui::MenuItem("About"))
            {
                m_statusMessage = std::string("Vestige FormulaWorkbench v")
                    + WORKBENCH_VERSION + " — FP-4 Formula Pipeline";
                m_statusTimer = 3.0f;
            }
            ImGui::EndMenu();
        }
        // Right-aligned version indicator
        {
            const char* versionText = WORKBENCH_VERSION;
            float textWidth = ImGui::CalcTextSize(versionText).x;
            float availWidth = ImGui::GetContentRegionAvail().x;
            if (availWidth > textWidth)
            {
                ImGui::SameLine(ImGui::GetWindowWidth() - textWidth - 16.0f);
                ImGui::TextDisabled("v%s", versionText);
            }
        }
        ImGui::EndMenuBar();
    }
}

// ---------------------------------------------------------------------------
// Closing, and the questions asked first
// ---------------------------------------------------------------------------

std::string Workbench::listUnsavedWork() const
{
    std::string work;
    if (m_hasHandEditedData)
        work += "- data points you typed or changed\n";
    work += listUnsavedValues();
    for (const std::string& name : m_unexportedImports)
        work += "- the imported formula '" + name + "', which is not exported\n";
    if (m_pysrJob.isRunning())
        work += "- the PySR search that is running\n";
    if (m_hasUnusedPysrResult)
        work += "- the equations PySR found, none of them imported\n";
    return work;
}

std::string Workbench::listUnsavedValues() const
{
    std::string work;
    if (m_hasFitResult && !m_isFitExported)
        work += "- a fit of '" + m_selectedFormulaName + "' that is not exported\n";
    if (m_coefficients != m_startingCoefficients && m_coefficients != m_exportedCoefficients)
        work += "- coefficients you changed\n";
    return work;
}

std::string Workbench::listWorkReplacedBy(const FormulaLibrary& opened) const
{
    std::string work;
    if (opened.findByName(m_selectedFormulaName) != nullptr)
        work += listUnsavedValues();
    for (const std::string& name : m_unexportedImports)
    {
        const FormulaDefinition* inFile = opened.findByName(name);
        const FormulaDefinition* inMemory = m_library.findByName(name);
        if (inFile && inMemory && inFile->toJson() != inMemory->toJson())
            work += "- the imported formula '" + name + "', which is not exported\n";
    }
    return work;
}

void Workbench::requestQuit()
{
    if (listUnsavedWork().empty())
        m_quitRequested = true;
    else
        m_isAskingToQuit = true;
}

namespace
{

enum class Answer
{
    NONE,
    CANCEL,
    GO_AHEAD
};

// Draws a box with two buttons until one is pressed. Enter and Escape cancel.
Answer askInBox(const char* title, const std::string& question, const std::string& goAheadLabel)
{
    if (!ImGui::IsPopupOpen(title))
    {
        ImGui::OpenPopup(title);
        // Enter presses the selected button only while the selection shows,
        // and using the mouse hides it.
        ImGui::SetNavCursorVisible(true);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    Answer answer = Answer::NONE;
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(question.c_str());
        ImGui::Separator();
        if (ImGui::Button(goAheadLabel.c_str()))
            answer = Answer::GO_AHEAD;
        // A wide gap keeps the button that cannot be undone apart.
        ImGui::SameLine(0.0f, ImGui::GetFontSize() * 2.0f);
        if (ImGui::Button("Cancel"))
            answer = Answer::CANCEL;
        ImGui::SetItemDefaultFocus();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            answer = Answer::CANCEL;
        if (answer != Answer::NONE)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return answer;
}

} // namespace

void Workbench::renderQuestions()
{
    // One at a time: two boxes opened side by side would close each other.
    if (m_isAskingToQuit)
    {
        const Answer answer = askInBox("Quit the Workbench?",
            "Closing now loses:\n" + listUnsavedWork(), "Quit and lose it");
        if (answer != Answer::NONE)
            m_isAskingToQuit = false;
        if (answer == Answer::GO_AHEAD)
            m_quitRequested = true;
    }
    else if (!m_csvToConfirm.empty())
    {
        const Answer answer = askInBox("Load into another formula?",
            "You opened the file dialog for '" + m_fileDialogFormula + "', and '"
                + m_selectedFormulaName + "' is selected now.\nFile: " + m_csvToConfirm + "\n",
            "Load into " + m_selectedFormulaName);
        if (answer == Answer::NONE)
            return;
        const std::string path = std::move(m_csvToConfirm);
        m_csvToConfirm.clear();
        if (answer == Answer::GO_AHEAD)
            importCsv(path);
    }
    else if (m_libraryToConfirm)
    {
        const Answer answer = askInBox("Replace your formulas?",
            "The library holds formulas of the same name.\nFile: " + m_libraryToConfirm->path
                + "\nOpening it loses:\n" + listWorkReplacedBy(m_libraryToConfirm->formulas),
            "Open and lose it");
        if (answer == Answer::NONE)
            return;
        const OpenedLibrary opened = std::move(*m_libraryToConfirm);
        m_libraryToConfirm.reset();
        if (answer == Answer::GO_AHEAD)
            addLibrary(opened);
    }
}

// ---------------------------------------------------------------------------
// Template browser
// ---------------------------------------------------------------------------

void Workbench::renderTemplateBrowser()
{
    ImGui::Begin("Template Browser");

    // Category filter
    auto categories = m_library.getCategories();
    if (ImGui::BeginCombo("Category", m_categoryFilter.c_str()))
    {
        if (ImGui::Selectable("All", m_categoryFilter == "All"))
            m_categoryFilter = "All";
        for (const auto& cat : categories)
        {
            if (ImGui::Selectable(cat.c_str(), m_categoryFilter == cat))
                m_categoryFilter = cat;
        }
        ImGui::EndCombo();
    }

    // Search
    ImGui::InputText("Search", m_searchBuf, sizeof(m_searchBuf));
    std::string search(m_searchBuf);

    ImGui::Separator();

    // Formula list
    auto allFormulas = (m_categoryFilter == "All")
        ? m_library.getAll()
        : m_library.findByCategory(m_categoryFilter);

    for (const auto* formula : allFormulas)
    {
        // Filter by search
        if (!search.empty())
        {
            std::string lower = formula->name;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
            std::string searchLower = search;
            std::transform(searchLower.begin(), searchLower.end(),
                           searchLower.begin(), ::tolower);
            if (lower.find(searchLower) == std::string::npos)
                continue;
        }

        bool selected = (m_selectedFormulaName == formula->name);
        if (ImGui::Selectable(formula->name.c_str(), selected))
            selectFormula(formula->name);
    }

    // Details of selected formula
    if (m_selectedFormula)
    {
        ImGui::Separator();
        ImGui::TextWrapped("Category: %s", m_selectedFormula->category.c_str());
        ImGui::TextWrapped("Description: %s", m_selectedFormula->description.c_str());
        ImGui::Text("Inputs: %zu", m_selectedFormula->inputs.size());
        for (const auto& input : m_selectedFormula->inputs)
        {
            ImGui::BulletText("%s (%s) [%s] default=%.3f",
                              input.name.c_str(),
                              formulaValueTypeToString(input.type),
                              input.unit.c_str(),
                              static_cast<double>(input.defaultValue));
        }
        ImGui::Text("Coefficients: %zu", m_selectedFormula->coefficients.size());
        for (const auto& [name, val] : m_selectedFormula->coefficients)
        {
            ImGui::BulletText("%s = %.6f", name.c_str(), static_cast<double>(val));
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Data editor  (Improvement #6: multi-variable synthetic controls)
// ---------------------------------------------------------------------------

void Workbench::renderDataEditor()
{
    ImGui::Begin("Data Editor");

    if (!m_selectedFormula)
    {
        ImGui::TextWrapped("Select a formula template from the Template Browser to begin.");
        ImGui::End();
        return;
    }

    // CSV import. PATH_MAX on Linux is 4096; a 256-byte buffer silently
    // truncates deeply-nested paths without any user signal.
    static char csvPath[4096] = "";
    ImGui::InputText("CSV Path", csvPath, sizeof(csvPath));
    ImGui::SameLine();
    if (ImGui::Button("Import"))
        importCsv(csvPath);
    ImGui::SameLine();
    if (ImGui::Button("Browse..."))
        openFileDialog();

    ImGui::SameLine();
    if (ImGui::Button("Generate Synthetic"))
        generateSyntheticData();

    // Synthetic data controls (Improvement #6)
    if (ImGui::CollapsingHeader("Synthetic Data Options"))
    {
        ImGui::InputInt("Sample Count", &m_syntheticCount);
        m_syntheticCount = std::max(2, std::min(m_syntheticCount, 10000));
        ImGui::InputFloat("Noise Level", &m_syntheticNoise, 0.001f, 0.01f, "%.4f");
        m_syntheticNoise = std::max(0.0f, std::min(m_syntheticNoise, 1.0f));
        ImGui::Checkbox("Multi-Variable Sweep", &m_multiVarSynthetic);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "When enabled, sweeps ALL scalar variables simultaneously,\n"
                "generating a grid of data points instead of sweeping only\n"
                "the first variable.");
        }
    }

    // Fit this formula to a different, expensive one (3D_E-S0004, 3D_E-1065), with
    // the step sweeps of Workbench 1.17.0.
    if (ImGui::CollapsingHeader("Fit to Another Formula"))
    {
        ImGui::TextWrapped(
            "Replace the data with another formula's curve, then fit the selected "
            "formula to it: a cheap approximation to the exact formula it replaces. "
            "Both formulas must read inputs of the same names.");
        if (ImGui::BeginCombo("Reference formula", m_referenceFormula.c_str()))
        {
            for (const FormulaDefinition* f : m_library.getAll())
            {
                const bool picked = (f->name == m_referenceFormula);
                if (ImGui::Selectable(f->name.c_str(), picked))
                    m_referenceFormula = f->name;
            }
            ImGui::EndCombo();
        }
        const FormulaDefinition* reference = m_library.findByName(m_referenceFormula);
        if (reference)
        {
            for (const auto& inp : reference->inputs)
            {
                if (inp.type != FormulaValueType::FLOAT)
                    continue;
                ReferenceSweepUi& sweep = m_referenceSweeps[inp.name];
                if (sweep.max <= sweep.min)
                {
                    sweep.min = inp.defaultValue * 0.1f;
                    sweep.max = inp.defaultValue * 3.0f;
                    if (sweep.max <= sweep.min)
                    {
                        sweep.min = 0.0f;
                        sweep.max = 10.0f;
                    }
                }
                ImGui::PushID(inp.name.c_str());
                ImGui::Text("%s", inp.name.c_str());
                ImGui::SetNextItemWidth(90);
                ImGui::InputFloat("Min", &sweep.min, 0.0f, 0.0f, "%.4f");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(90);
                ImGui::InputFloat("Max", &sweep.max, 0.0f, 0.0f, "%.4f");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(90);
                ImGui::InputFloat("Step", &sweep.step, 0.0f, 0.0f, "%.4f");
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip(
                        "A fixed step from Min to Max, both ends included.\n"
                        "0 spreads Sample Count points evenly instead.");
                }
                ImGui::PopID();
            }
            if (ImGui::Button("Sample Reference Curve"))
                sampleReferenceCurve();
        }
    }

    ImGui::Text("Data points: %zu", m_dataPoints.points().size());

    // Determine columns from formula inputs
    const auto& inputs = m_selectedFormula->inputs;
    std::vector<std::string> scalarInputs;
    for (const auto& inp : inputs)
    {
        if (inp.type == FormulaValueType::FLOAT)
            scalarInputs.push_back(inp.name);
    }

    // Add/remove row buttons
    if (ImGui::Button("+ Add Row"))
    {
        DataPoint dp;
        for (const auto& inp : inputs)
            dp.variables[inp.name] = inp.defaultValue;
        dp.observed = 0.0f;
        editData().push_back(dp);
        m_hasHandEditedData = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear All") && !m_dataPoints.points().empty())
    {
        editData().clear();
        m_hasHandEditedData = false;
    }

    // Data table
    size_t numCols = scalarInputs.size() + 1;  // inputs + observed
    if (numCols > 1 && ImGui::BeginTable("DataTable",
            static_cast<int>(numCols + 1),
            ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable |
            ImGuiTableFlags_ScrollY,
            ImVec2(0, 300)))
    {
        // Header row
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 40.0f);
        for (const auto& name : scalarInputs)
            ImGui::TableSetupColumn(name.c_str());
        ImGui::TableSetupColumn("Observed");
        ImGui::TableHeadersRow();

        // Data rows, only those in view: a data set can have 100,000.
        int toRemove = -1;
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_dataPoints.points().size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                const size_t i = static_cast<size_t>(row);
                const DataPoint& point = m_dataPoints.points()[i];
                ImGui::TableNextRow();
                ImGui::PushID(row);

                // Row number with remove button
                ImGui::TableNextColumn();
                if (ImGui::SmallButton("X"))
                    toRemove = row;
                ImGui::SameLine();
                ImGui::Text("%zu", i + 1);

                // Variable columns
                for (const auto& name : scalarInputs)
                {
                    ImGui::TableNextColumn();
                    // "nan" shows a value the imported file did not give; reading
                    // it with [] would store a 0 that is then fitted as data.
                    const auto cell = point.variables.find(name);
                    float val = cell != point.variables.end()
                        ? cell->second : std::numeric_limits<float>::quiet_NaN();
                    ImGui::SetNextItemWidth(-1);
                    ImGui::PushID(name.c_str());
                    if (ImGui::InputFloat("##value", &val, 0.0f, 0.0f, "%.4f"))
                    {
                        editData()[i].variables[name] = val;
                        m_hasHandEditedData = true;
                    }
                    ImGui::PopID();
                }

                // Observed column
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1);
                float observed = point.observed;
                if (ImGui::InputFloat("##observed", &observed, 0.0f, 0.0f, "%.4f"))
                {
                    editData()[i].observed = observed;
                    m_hasHandEditedData = true;
                }

                ImGui::PopID();
            }
        }

        ImGui::EndTable();

        if (toRemove >= 0)
        {
            std::vector<DataPoint>& points = editData();
            points.erase(points.begin() + toRemove);
            m_hasHandEditedData = !points.empty();
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Fitting controls  (Improvements #4, #5, #9, #10)
// ---------------------------------------------------------------------------

void Workbench::renderFittingControls()
{
    ImGui::Begin("Fitting Controls");

    if (!m_selectedFormula)
    {
        ImGui::TextWrapped("Select a formula first.");
        ImGui::End();
        return;
    }

    // Undo/Redo buttons (Improvement #9)
    {
        bool canUndo = !m_undoStack.empty();
        bool canRedo = !m_redoStack.empty();
        if (!canUndo)
            ImGui::BeginDisabled();
        if (ImGui::Button("Undo"))
            undo();
        if (!canUndo)
            ImGui::EndDisabled();

        ImGui::SameLine();

        if (!canRedo)
            ImGui::BeginDisabled();
        if (ImGui::Button("Redo"))
            redo();
        if (!canRedo)
            ImGui::EndDisabled();

        if (!m_undoStack.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(%s)", m_undoStack.back().description.c_str());
        }
    }

    ImGui::Separator();

    // Editable coefficient initial values with bounds (Improvement #4)
    ImGui::Text("Initial Coefficients:");

    // §3.2 — "seeded from history" badge. When selectFormula()
    // pulled initial values out of .fit_history.json instead of the
    // library defaults, surface that here: the user needs to know
    // why their coefficients look different from a fresh template.
    // Silent seeding would make convergence behaviour feel
    // non-deterministic.
    if (m_seededFromHistory)
    {
        ImGui::SameLine();
        ImVec4 seedBadgeColor(0.35f, 0.65f, 1.0f, 1.0f);  // soft blue
        ImGui::PushStyleColor(ImGuiCol_Text, seedBadgeColor);
        if (!m_seededFromTimestamp.empty() && m_seededSimilarity > 0.0f)
        {
            // W6 — include the data-shape similarity score so the
            // user can tell a strong match (≥0.9) from a borderline
            // one (≈0.5). A weak similarity means the seed is
            // nudging LM in the right ballpark but not pinpointing
            // the answer.
            ImGui::Text("(seeded from fit @ %s, data similarity %.2f)",
                        m_seededFromTimestamp.c_str(),
                        m_seededSimilarity);
        }
        else if (!m_seededFromTimestamp.empty())
        {
            ImGui::Text("(seeded from fit @ %s)",
                        m_seededFromTimestamp.c_str());
        }
        else
        {
            ImGui::Text("(seeded from prior fit)");
        }
        ImGui::PopStyleColor();
    }
    for (auto& [name, val] : m_coefficients)
    {
        ImGui::PushID(name.c_str());

        ImGui::SetNextItemWidth(120);
        if (ImGui::InputFloat("##val", &val, 0.0f, 0.0f, "%.6f"))
        {
            // Coefficient edited manually -- no undo push here;
            // undo is pushed on fit/apply actions, not per-keystroke.
        }
        ImGui::SameLine();
        ImGui::Text("%s", name.c_str());

        // Coefficient bound controls (Improvement #4)
        CoeffBound& bound = m_coeffBounds[name];
        ImGui::SameLine();
        ImGui::Checkbox("Bound", &bound.enabled);
        if (bound.enabled)
        {
            ImGui::Indent(20.0f);
            ImGui::SetNextItemWidth(80);
            ImGui::InputFloat("Min", &bound.lower, 0.0f, 0.0f, "%.4f");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(80);
            ImGui::InputFloat("Max", &bound.upper, 0.0f, 0.0f, "%.4f");
            if (bound.lower > bound.upper)
                std::swap(bound.lower, bound.upper);
            ImGui::Unindent(20.0f);
        }

        ImGui::PopID();
    }

    ImGui::Separator();

    // Config
    if (ImGui::CollapsingHeader("Algorithm Config"))
    {
        ImGui::InputInt("Max Iterations", &m_fitConfig.maxIterations);
        m_fitConfig.maxIterations = std::max(1, m_fitConfig.maxIterations);
        ImGui::InputFloat("Convergence Threshold", &m_fitConfig.convergenceThreshold,
                          0.0f, 0.0f, "%.1e");
        ImGui::InputFloat("Initial Lambda", &m_fitConfig.initialLambda,
                          0.0f, 0.0f, "%.1e");
    }

    // Workbench 1.17.0: weighted fit and the worst-case error limit (3D_E-1065)
    if (ImGui::CollapsingHeader("Weighting and Error Limit"))
    {
        ImGui::Checkbox("Weight a region more (weighted fit)", &m_fitEmphasis.enabled);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "Samples whose chosen input lies between From and To count Weight\n"
                "times as much. Use it where the error shows most: forward scatter,\n"
                "tonemap highlights, grazing angles. Reported errors stay unweighted.");
        }
        if (m_fitEmphasis.enabled)
        {
            if (ImGui::BeginCombo("Input", m_fitEmphasis.variable.c_str()))
            {
                for (const auto& inp : m_selectedFormula->inputs)
                {
                    if (inp.type != FormulaValueType::FLOAT)
                        continue;
                    const bool picked = (inp.name == m_fitEmphasis.variable);
                    if (ImGui::Selectable(inp.name.c_str(), picked))
                        m_fitEmphasis.variable = inp.name;
                }
                ImGui::EndCombo();
            }
            ImGui::InputFloat("From", &m_fitEmphasis.from, 0.0f, 0.0f, "%.4f");
            ImGui::InputFloat("To", &m_fitEmphasis.to, 0.0f, 0.0f, "%.4f");
            ImGui::InputFloat("Weight", &m_fitEmphasis.weight, 0.0f, 0.0f, "%.2f");
            if (m_fitEmphasis.weight < 0.0f)
                m_fitEmphasis.weight = 0.0f;
        }

        ImGui::Checkbox("Check worst-case error limit", &m_limitMaxError);
        if (m_limitMaxError)
        {
            ImGui::InputFloat("Max error limit", &m_maxErrorLimit, 0.0f, 0.0f, "%.5f");
            if (m_maxErrorLimit < 0.0f)
                m_maxErrorLimit = 0.0f;
        }
    }

    ImGui::Separator();

    // Fit button
    bool canFit = !m_dataPoints.points().empty() && !m_coefficients.empty();
    if (!canFit)
        ImGui::BeginDisabled();

    if (ImGui::Button("Fit Coefficients", ImVec2(200, 40)))
        runFit();

    if (!canFit)
        ImGui::EndDisabled();

    // Results
    if (m_hasFitResult)
    {
        ImGui::Separator();
        ImGui::Text("Status: %s", m_fitResult.statusMessage.c_str());

        if (m_fitResult.converged)
            ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "CONVERGED");
        else
            ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f), "NOT CONVERGED");

        ImGui::Text("Iterations: %d / %d", m_fitResult.iterations,
                     m_fitConfig.maxIterations);

        // Progress bar (Improvement #5)
        float progress = (m_fitConfig.maxIterations > 0)
            ? static_cast<float>(m_fitResult.iterations) /
              static_cast<float>(m_fitConfig.maxIterations)
            : 1.0f;
        progress = std::min(progress, 1.0f);
        char progressLabel[64];
        std::snprintf(progressLabel, sizeof(progressLabel), "%d / %d iterations",
                      m_fitResult.iterations, m_fitConfig.maxIterations);
        ImGui::ProgressBar(progress, ImVec2(-1, 0), progressLabel);

        ImGui::Text("R-squared:  %.6f", static_cast<double>(m_fitResult.rSquared));
        ImGui::Text("RMSE:       %.6f", static_cast<double>(m_fitResult.rmse));
        ImGui::Text("Max Error:  %.6f", static_cast<double>(m_fitResult.maxError));
        if (m_limitMaxError)
        {
            if (!hasFitNumbers(m_fitResult))
                ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f),
                                   "No error to check: the formula gives no number for this data");
            else if (maxErrorWithinLimit(m_fitResult, m_maxErrorLimit))
                ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f),
                                   "Within the %.5f error limit", static_cast<double>(m_maxErrorLimit));
            else
                ImGui::TextColored(ImVec4(0.8f, 0.2f, 0.2f, 1.0f),
                                   "Over the %.5f error limit", static_cast<double>(m_maxErrorLimit));
        }

        // Convergence history chart (Improvement #5)
        if (!m_convergenceHistory.empty())
        {
            ImGui::Separator();
            ImGui::Text("Convergence History:");

            // Prepare arrays for ImPlot
            std::vector<float> histIter;
            std::vector<float> histResid;
            histIter.reserve(m_convergenceHistory.size());
            histResid.reserve(m_convergenceHistory.size());
            for (const auto& cp : m_convergenceHistory)
            {
                histIter.push_back(static_cast<float>(cp.iteration));
                histResid.push_back(cp.residual);
            }

            if (ImPlot::BeginPlot("##Convergence", ImVec2(-1, 150)))
            {
                ImPlot::SetupAxes("Max Iterations", "R-squared");
                ImPlot::PlotLine("R2", histIter.data(), histResid.data(),
                                 static_cast<int>(histIter.size()));
                ImPlot::EndPlot();
            }
        }

        ImGui::Separator();
        ImGui::Text("Fitted Coefficients:");
        for (const auto& [name, val] : m_fitResult.coefficients)
        {
            ImGui::BulletText("%s = %.6f", name.c_str(), static_cast<double>(val));
        }

        // Apply fitted values as new initial values
        if (ImGui::Button("Apply to Initial Values"))
        {
            pushUndo("Apply fitted values");
            m_coefficients = m_fitResult.coefficients;
            m_statusMessage = "Fitted values applied as initial values.";
            m_statusTimer = 2.0f;
        }
    }

    // Stability warnings (Improvement #10)
    if (!m_stabilityWarnings.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "Stability Warnings:");
        for (const auto& warning : m_stabilityWarnings)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "  - %s",
                               warning.c_str());
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Visualizer (ImPlot)  (Improvement #3: quality tier comparison)
// ---------------------------------------------------------------------------

void Workbench::renderVisualizer()
{
    ImGui::Begin("Curve Visualizer");

    if (!m_selectedFormula || m_dataPoints.points().empty())
    {
        ImGui::TextWrapped(
            "Select a formula and add data points to see the visualization.");
        ImGui::End();
        return;
    }

    // Choose which variable to plot on X axis
    const auto& inputs = m_selectedFormula->inputs;
    std::vector<std::string> scalarInputs;
    for (const auto& inp : inputs)
    {
        if (inp.type == FormulaValueType::FLOAT)
            scalarInputs.push_back(inp.name);
    }

    if (!scalarInputs.empty())
    {
        if (m_plotVariable.empty())
            m_plotVariable = scalarInputs[0];

        if (ImGui::BeginCombo("X Axis Variable", m_plotVariable.c_str()))
        {
            for (const auto& name : scalarInputs)
            {
                if (ImGui::Selectable(name.c_str(), m_plotVariable == name))
                {
                    m_plotVariable = name;
                    rebuildVisualizationCache();
                }
            }
            ImGui::EndCombo();
        }
    }

    // Quality comparison checkbox (Improvement #3)
    if (ImGui::Checkbox("Show Quality Comparison", &m_showQualityComparison))
        rebuildVisualizationCache();
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip(
            "Overlay the APPROXIMATE tier curve alongside the FULL tier curve\n"
            "to compare quality tiers visually.");
    }

    // Build data arrays for plotting
    if (m_plotCacheGuard.needsRebuild(m_dataPoints.revision(), m_plotVariable, m_selectedFormulaName))
        rebuildVisualizationCache();

    // Main plot
    if (ImPlot::BeginPlot("Curve Fit", ImVec2(-1, 300)))
    {
        ImPlot::SetupAxes(m_plotVariable.c_str(), "Value");

        // Scatter plot of data points
        if (!m_dataX.empty())
        {
            ImPlotSpec scatterSpec;
            scatterSpec.Marker = ImPlotMarker_Circle;
            scatterSpec.MarkerSize = 5;
            ImPlot::PlotScatter("Data", m_dataX.data(), m_dataY.data(),
                                static_cast<int>(m_dataX.size()), scatterSpec);
        }

        // Fitted curve (only if we have a fit result)
        if (m_hasFitResult && !m_curveX.empty())
        {
            ImPlot::PlotLine("Fitted (Full)", m_curveX.data(), m_curveY.data(),
                             static_cast<int>(m_curveX.size()));

            // Approximate tier overlay (Improvement #3)
            // ImPlot auto-assigns a distinct color to each named series
            if (m_showQualityComparison && !m_approxCurveY.empty() &&
                m_approxCurveY.size() == m_curveX.size())
            {
                ImPlot::PlotLine("Fitted (Approx)", m_curveX.data(),
                                 m_approxCurveY.data(),
                                 static_cast<int>(m_curveX.size()));
            }
        }

        ImPlot::EndPlot();
    }

    if (m_hasFitResult && !m_curveX.empty() && !m_curveHeldInputs.empty())
        ImGui::TextWrapped("Curve drawn at %s.", m_curveHeldInputs.c_str());

    // Residual plot
    if (m_showResidualPlot && m_hasFitResult && !m_residuals.empty())
    {
        if (ImPlot::BeginPlot("Residuals", ImVec2(-1, 200)))
        {
            ImPlot::SetupAxes(m_plotVariable.c_str(), "Residual");

            // Zero line
            float xRange[2] = {m_dataX.front(), m_dataX.back()};
            float yZero[2] = {0.0f, 0.0f};
            ImPlot::PlotLine("##zero", xRange, yZero, 2);

            ImPlotSpec residSpec;
            residSpec.Marker = ImPlotMarker_Diamond;
            residSpec.MarkerSize = 4;
            ImPlot::PlotScatter("Residuals", m_dataX.data(), m_residuals.data(),
                                static_cast<int>(m_dataX.size()), residSpec);

            ImPlot::EndPlot();
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Validation panel  (Improvement #11: export to C++/GLSL)
// ---------------------------------------------------------------------------

void Workbench::renderValidation()
{
    ImGui::Begin("Validation");

    if (!m_selectedFormula)
    {
        ImGui::TextWrapped("Select a formula first.");
        ImGui::End();
        return;
    }

    ImGui::SliderFloat("Train/Test Split", &m_trainRatio, 0.5f, 0.95f, "%.0f%% train",
                       ImGuiSliderFlags_AlwaysClamp);

    bool canValidate = m_dataPoints.points().size() >= 4 && !m_coefficients.empty();
    if (!canValidate)
        ImGui::BeginDisabled();

    if (ImGui::Button("Run Validation"))
        runValidation();

    if (!canValidate)
        ImGui::EndDisabled();

    if (m_hasValidation)
    {
        ImGui::Separator();

        ImGui::Columns(2, "ValidationColumns");
        ImGui::Text("Training Set");
        ImGui::Text("R-squared: %.4f", static_cast<double>(m_trainResult.rSquared));
        ImGui::Text("RMSE: %.4f", static_cast<double>(m_trainResult.rmse));
        ImGui::Text("Max Error: %.4f", static_cast<double>(m_trainResult.maxError));
        ImGui::Text("Converged: %s", m_trainResult.converged ? "Yes" : "No");

        ImGui::NextColumn();
        ImGui::Text("Test Set");
        ImGui::Text("R-squared: %.4f", static_cast<double>(m_testResult.rSquared));
        ImGui::Text("RMSE: %.4f", static_cast<double>(m_testResult.rmse));
        ImGui::Text("Max Error: %.4f", static_cast<double>(m_testResult.maxError));

        ImGui::Columns(1);

        // Overfitting warning
        float rDiff = m_trainResult.rSquared - m_testResult.rSquared;
        if (rDiff > 0.1f)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f),
                               "Warning: possible overfitting (train R2 >> test R2)");
        }
    }

    // Statistical diagnostics
    if (m_hasFitResult)
    {
        ImGui::Separator();
        if (m_fitDiagnostics.adjustedRSquaredDefined)
            ImGui::Text("Adjusted R²: %.4f", static_cast<double>(m_fitDiagnostics.adjustedRSquared));
        else
            ImGui::TextUnformatted("Adjusted R²: n/a (too few points)");
        if (m_fitDiagnostics.aicBicDefined)
        {
            ImGui::Text("AIC: %.1f", static_cast<double>(m_fitDiagnostics.aic));
            ImGui::Text("BIC: %.1f", static_cast<double>(m_fitDiagnostics.bic));
        }
        else
        {
            // Too few points also leaves adjusted R² undefined; otherwise
            // the fit is exact (SSE 0).
            ImGui::TextUnformatted(m_fitDiagnostics.adjustedRSquaredDefined
                ? "AIC, BIC: n/a (exact fit)"
                : "AIC, BIC: n/a (too few points)");
        }
        ImGui::Text("Parameters: %d", m_fitDiagnostics.paramCount);
    }

    ImGui::Checkbox("Show Residual Plot", &m_showResidualPlot);

    ImGui::Separator();

    // Export section
    ImGui::Text("Export");
    ImGui::InputText("Output Path", m_exportPath, sizeof(m_exportPath));
    if (ImGui::Button("Export to JSON"))
        exportFormula(m_exportPath);

    // W4 — pin-this-fit toggle. Silently-remembered seeding made
    // outlier fits poison the history well; this lets the user
    // keep the export without the history side-effect.
    ImGui::SameLine();
    ImGui::Checkbox("Remember for future seeding##remember_fit",
                    &m_rememberFitForSeeding);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip(
            "On: the fit is appended to .fit_history.json with "
            "user_action=\"exported\" and seeds future Levenberg-\n"
            "Marquardt starts for this formula (§3.2).\n"
            "Off: the fit is still logged but with "
            "user_action=\"discarded\", so it won't be picked up as\n"
            "a seed next session. Useful for one-off experimental fits.");
    }

    // C++/GLSL export buttons (Improvement #11)
    if (m_selectedFormula)
    {
        ImGui::Separator();
        ImGui::Text("Copy Formula as Code:");

        if (ImGui::Button("Copy as C++"))
            copyFormulaAs(CodeLanguage::CPP);
        ImGui::SameLine();
        if (ImGui::Button("Copy as GLSL"))
            copyFormulaAs(CodeLanguage::GLSL);
    }

    ImGui::End();
}

void Workbench::copyFormulaAs(CodeLanguage language)
{
    if (!m_selectedFormula)
        return;
    m_statusTimer = 2.0f;
    if (!m_selectedFormula->getExpression(QualityTier::FULL))
    {
        m_statusMessage = "This formula has no expression to copy.";
        return;
    }

    // The fitted coefficients or, before a fit, the ones on screen.
    FormulaDefinition formula = m_selectedFormula->clone();
    formula.coefficients = m_hasFitResult ? m_fitResult.coefficients : m_coefficients;
    try
    {
        const std::string code = language == CodeLanguage::CPP
            ? CodegenCpp::generateFunction(formula)
            : CodegenGlsl::generateSnippet(formula, formula.coefficients);
        ImGui::SetClipboardText(code.c_str());
        m_statusMessage = language == CodeLanguage::CPP ? "C++ code copied to clipboard."
                                                        : "GLSL code copied to clipboard.";
    }
    catch (const std::exception& e)
    {
        m_statusMessage = std::string("Not copied: ") + e.what();
        m_statusTimer = 5.0f;
    }
}

// ---------------------------------------------------------------------------
// Preset browser
// ---------------------------------------------------------------------------

void Workbench::renderPresetBrowser()
{
    ImGui::Begin("Preset Browser");

    ImGui::InputText("Search##preset", m_presetSearchBuf, sizeof(m_presetSearchBuf));
    std::string search(m_presetSearchBuf);

    ImGui::Separator();

    // Category tabs
    auto categories = m_presetLibrary.getCategories();
    static std::string selectedCategory = "All";

    if (ImGui::BeginTabBar("PresetCategories"))
    {
        if (ImGui::BeginTabItem("All"))
        {
            selectedCategory = "All";
            ImGui::EndTabItem();
        }
        for (const auto& cat : categories)
        {
            if (ImGui::BeginTabItem(cat.c_str()))
            {
                selectedCategory = cat;
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }

    // Preset list
    auto presets = (selectedCategory == "All")
        ? m_presetLibrary.getAll()
        : m_presetLibrary.findByCategory(selectedCategory);

    for (const auto* preset : presets)
    {
        // Filter by search
        if (!search.empty())
        {
            std::string lower = preset->displayName;
            std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
            std::string searchLower = search;
            std::transform(searchLower.begin(), searchLower.end(),
                           searchLower.begin(), ::tolower);
            if (lower.find(searchLower) == std::string::npos)
                continue;
        }

        bool selected = (m_selectedPresetName == preset->name);
        if (ImGui::Selectable(preset->displayName.c_str(), selected))
            m_selectedPresetName = preset->name;
    }

    // Details of selected preset
    const FormulaPreset* selectedPreset = m_presetLibrary.findByName(m_selectedPresetName);
    if (selectedPreset)
    {
        ImGui::Separator();
        ImGui::TextWrapped("Category: %s", selectedPreset->category.c_str());
        ImGui::TextWrapped("%s", selectedPreset->description.c_str());

        ImGui::Text("Overrides (%zu formulas):", selectedPreset->overrides.size());
        for (const auto& ov : selectedPreset->overrides)
        {
            if (ImGui::TreeNode(ov.formulaName.c_str()))
            {
                if (!ov.description.empty())
                    ImGui::TextWrapped("%s", ov.description.c_str());
                for (const auto& [name, val] : ov.coefficients)
                {
                    ImGui::BulletText("%s = %.6f", name.c_str(),
                                     static_cast<double>(val));
                }
                ImGui::TreePop();
            }
        }

        ImGui::Separator();
        if (ImGui::Button("Apply Preset to Library"))
            applyPresetToLibrary(*selectedPreset);
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void Workbench::selectFormula(const std::string& name)
{
    if (name != m_selectedFormulaName)
    {
        // These hold the coefficients of the formula being left.
        m_undoStack.clear();
        m_redoStack.clear();
    }
    m_selectedFormulaName = name;
    m_selectedFormula = m_library.findByName(name);

    if (m_selectedFormula)
    {
        // Copy coefficients as initial fit values
        m_coefficients = m_selectedFormula->coefficients;
        m_seededFromHistory = false;
        m_seededFromTimestamp.clear();
        m_seededSimilarity = 0.0f;

        // The weighted-fit region names an input of the formula just picked.
        m_fitEmphasis.variable.clear();
        for (const auto& inp : m_selectedFormula->inputs)
        {
            if (inp.type == FormulaValueType::FLOAT)
            {
                m_fitEmphasis.variable = inp.name;
                break;
            }
        }

        // §3.2 — seed LM starting point from the most recent
        // exported fit for this formula, if one exists. LM is
        // sensitive to initial guesses; a starting point near the
        // previous converged minimum typically converges in far
        // fewer iterations than the library's static default. The
        // coefficient names must match between history and current
        // library definition — mismatches (library evolved since
        // the fit was recorded) are silently skipped, so stale
        // history degrades gracefully.
        {
            FitHistory history(".fit_history.json");
            if (history.load())
            {
                const auto prior = history.lastExportedCoeffsFor(name);
                if (!prior.empty())
                {
                    bool any_applied = false;
                    for (auto& [coeff_name, val] : m_coefficients)
                    {
                        auto it = prior.find(coeff_name);
                        if (it != prior.end())
                        {
                            val = it->second;
                            any_applied = true;
                        }
                    }
                    if (any_applied)
                    {
                        m_seededFromHistory = true;
                        // Pull the timestamp from the matching
                        // entry so the UI badge can name it.
                        const auto entries = history.forFormula(name);
                        for (auto it = entries.rbegin(); it != entries.rend(); ++it)
                        {
                            if (it->user_action == "exported")
                            {
                                m_seededFromTimestamp = it->timestamp;
                                break;
                            }
                        }
                    }
                }
            }
        }

        m_startingCoefficients = m_coefficients;
        m_exportedCoefficients.clear();

        editData().clear();
        m_hasHandEditedData = false;
        m_curveX.clear();
        m_curveY.clear();
        m_approxCurveY.clear();
        m_dataX.clear();
        m_dataY.clear();
        m_residuals.clear();
        m_coeffBounds.clear();

        // Default plot variable
        for (const auto& inp : m_selectedFormula->inputs)
        {
            if (inp.type == FormulaValueType::FLOAT)
            {
                m_plotVariable = inp.name;
                break;
            }
        }
    }
}

void Workbench::clearFit()
{
    m_hasFitResult = false;
    m_hasValidation = false;
    m_convergenceHistory.clear();
    m_stabilityWarnings.clear();
}

void Workbench::dropFit()
{
    clearFit();
    rebuildVisualizationCache();
}

std::vector<DataPoint>& Workbench::editData()
{
    clearFit();
    return m_dataPoints.edit();
}

void Workbench::applyPresetToLibrary(const FormulaPreset& preset)
{
    pushUndo("Apply preset: " + preset.displayName);
    std::vector<std::string> changedFormulas;
    for (const auto& change : preset.overrides)
        changedFormulas.push_back(change.formulaName);
    m_undoStack.back().library = libraryValuesOf(changedFormulas);

    const size_t applied = FormulaPresetLibrary::applyPreset(preset, m_library);
    m_statusMessage = "Applied preset '" + preset.displayName +
                      "' (" + std::to_string(applied) + " formulas updated)";
    m_statusTimer = 3.0f;

    if (!m_selectedFormula)
        return;

    // Only the coefficients the preset names change on screen. Selecting the
    // formula again would show them too, but it clears the loaded data.
    for (const auto& change : preset.overrides)
    {
        if (change.formulaName != m_selectedFormulaName)
            continue;
        // The library leaves such a formula as it was.
        const bool isRefused = std::any_of(change.coefficients.begin(), change.coefficients.end(),
            [this](const auto& coefficient) { return m_selectedFormula->hasInput(coefficient.first); });
        if (isRefused)
            continue;
        for (const auto& [name, value] : change.coefficients)
            m_coefficients[name] = value;
        dropFit();
        m_seededFromHistory = false;
        m_seededFromTimestamp.clear();
        m_seededSimilarity = 0.0f;
    }
}

// ---------------------------------------------------------------------------
// W6 — data-shape-aware re-seed once data is loaded
// ---------------------------------------------------------------------------
//
// selectFormula() seeds m_coefficients from the newest exported fit
// regardless of data similarity — it has to, because there's no data
// yet to compute a meta-feature fingerprint against. As soon as the
// user imports a CSV or generates synthetic data, importCsv() /
// generateSyntheticData() call this method to replace that provisional
// seed with one chosen by shape-match. If nothing in history clears
// the similarity threshold, fall back to the library's default
// coefficients — a mismatched seed is worse than a cold start.

void Workbench::reseedFromHistoryForCurrentData()
{
    if (!m_selectedFormula || m_dataPoints.points().empty())
        return;   // selectFormula's provisional seed stands until data arrives

    FitHistory history(".fit_history.json");
    if (!history.load())
        return;

    const auto currentMeta = FitHistory::computeMeta(m_dataPoints.points());
    const auto seed = history.bestSeedFor(m_selectedFormulaName, currentMeta);

    if (seed.coefficients.empty())
    {
        // No entry met the threshold — revert to library defaults.
        // Cleaner than leaving the selectFormula-time seed in place
        // when we now know it doesn't match the data well.
        m_coefficients          = m_selectedFormula->coefficients;
        m_startingCoefficients  = m_coefficients;
        m_seededFromHistory     = false;
        m_seededFromTimestamp.clear();
        m_seededSimilarity      = 0.0f;
        return;
    }

    bool any_applied = false;
    for (auto& [coeff_name, val] : m_coefficients)
    {
        auto it = seed.coefficients.find(coeff_name);
        if (it != seed.coefficients.end())
        {
            val = it->second;
            any_applied = true;
        }
    }
    if (any_applied)
    {
        m_seededFromHistory     = true;
        m_seededFromTimestamp   = seed.timestamp;
        m_seededSimilarity      = seed.similarity;
        m_startingCoefficients  = m_coefficients;
    }
}

std::string Workbench::listMissingInputs() const
{
    const ExprNode* expr = m_selectedFormula
        ? m_selectedFormula->getExpression(QualityTier::FULL) : nullptr;
    if (!expr)
        return {};

    std::vector<std::string> names;
    expr->collectVariables(names);
    std::string missing;
    for (const std::string& name : names)
    {
        const bool everyPointHasIt = m_coefficients.count(name) > 0
            || std::all_of(m_dataPoints.points().begin(), m_dataPoints.points().end(),
                           [&name](const DataPoint& dp) { return dp.variables.count(name) > 0; });
        if (!everyPointHasIt)
            missing += (missing.empty() ? "'" : ", '") + name + "'";
    }
    return missing;
}

void Workbench::showFitNotRun(const std::string& reason)
{
    m_hasFitResult = false;
    m_convergenceHistory.clear();
    m_stabilityWarnings.clear();
    m_statusMessage = "Fit could not run: " + reason;
    m_statusTimer = 5.0f;
}

// ---------------------------------------------------------------------------
// runFit  (Improvements #4, #5, #10)
// ---------------------------------------------------------------------------

FitResult Workbench::fitAsSet(const std::vector<DataPoint>& data, bool& clamped) const
{
    FitResult result = fitWithEmphasis(*m_selectedFormula, data, m_coefficients,
                                       QualityTier::FULL, m_fitConfig, m_fitEmphasis);
    // Improvement #4. A clamp that moves a value re-scores the fit, so the
    // statistics are those of the coefficients that will be exported.
    clamped = clampFitToBounds(*m_selectedFormula, data, m_coeffBounds, result);
    return result;
}

void Workbench::runFit()
{
    if (!m_selectedFormula || m_dataPoints.points().empty() || m_coefficients.empty())
        return;

    if (const std::string missing = listMissingInputs(); !missing.empty())
    {
        showFitNotRun("the data has no value for " + missing + " in one or more rows.");
        return;
    }

    m_convergenceHistory.clear();
    bool clamped = false;
    m_fitResult = fitAsSet(m_dataPoints.points(), clamped);

    // The fitter returns no coefficients when it could not start, for example
    // with fewer points than coefficients. There is then no curve to evaluate.
    if (m_fitResult.coefficients.empty())
    {
        showFitNotRun(m_fitResult.statusMessage);
        return;
    }

    // Convergence chart (Improvement #5): the fitter reports only its last state,
    // so the points before it come from fits stopped early, at 1, 2, 4 ...
    // iterations. None runs as long as the fit above, whose own result is the
    // last point.
    const int iterationsRun = std::min(m_fitResult.iterations + 1, m_fitConfig.maxIterations);
    for (int step = 1; step < iterationsRun; step = step > iterationsRun / 2 ? iterationsRun : step * 2)
    {
        FitConfig stepConfig = m_fitConfig;
        stepConfig.maxIterations = step;
        const FitResult stepResult = fitWithEmphasis(
            *m_selectedFormula, m_dataPoints.points(), m_coefficients,
            QualityTier::FULL, stepConfig, m_fitEmphasis);
        m_convergenceHistory.push_back({step, stepResult.rSquared});
    }
    m_convergenceHistory.push_back({iterationsRun, m_fitResult.rSquared});

    pushUndo("Before curve fit");

    m_hasFitResult = true;
    m_isFitExported = false;

    m_statusMessage = m_fitResult.converged
        ? "Fit converged! R2=" + std::to_string(m_fitResult.rSquared)
        : "Fit did not converge: " + m_fitResult.statusMessage;
    if (clamped)
        m_statusMessage += " (clamped to bounds)";
    m_statusTimer = 3.0f;

    // Check numeric stability (Improvement #10)
    checkStability();

    // Adjusted R², AIC, BIC
    m_fitDiagnostics = computeFitDiagnostics(
        m_fitResult, static_cast<int>(m_dataPoints.points().size()));

    rebuildVisualizationCache();
}

void Workbench::runValidation()
{
    if (!m_selectedFormula || m_dataPoints.points().size() < 4)
        return;

    if (const std::string missing = listMissingInputs(); !missing.empty())
    {
        m_hasValidation = false;
        m_statusMessage = "Validation could not run: the data has no value for " + missing
                        + " in one or more rows.";
        m_statusTimer = 5.0f;
        return;
    }

    // Shuffle and split
    std::vector<DataPoint> shuffled = m_dataPoints.points();
    std::mt19937 rng(42);
    std::shuffle(shuffled.begin(), shuffled.end(), rng);

    size_t trainSize = static_cast<size_t>(
        static_cast<float>(shuffled.size()) * m_trainRatio);
    trainSize = std::max<size_t>(trainSize, 1);
    trainSize = std::min(trainSize, shuffled.size() - 1);

    std::vector<DataPoint> trainData(shuffled.begin(),
                                     shuffled.begin() + static_cast<long>(trainSize));
    std::vector<DataPoint> testData(shuffled.begin() + static_cast<long>(trainSize),
                                    shuffled.end());

    // Fit the training data as Fit Coefficients would, so the scores are
    // those of the kind of fit that is exported.
    bool clamped = false;
    m_trainResult = fitAsSet(trainData, clamped);
    if (m_trainResult.coefficients.empty())
    {
        m_hasValidation = false;
        m_statusMessage = "Validation could not run on the " + std::to_string(trainSize)
                        + " training points: " + m_trainResult.statusMessage;
        m_statusTimer = 5.0f;
        return;
    }

    // Evaluate on test data using fitted coefficients
    ExpressionEvaluator eval;
    const ExprNode* expr = m_selectedFormula->getExpression(QualityTier::FULL);
    if (!expr)
        return;

    std::unordered_map<std::string, float> coeffMap(
        m_trainResult.coefficients.begin(), m_trainResult.coefficients.end());

    double sumSqResid = 0.0;
    float maxErr = 0.0f;
    double sumObs = 0.0;
    for (const auto& dp : testData)
        sumObs += static_cast<double>(dp.observed);
    double meanObs = sumObs / static_cast<double>(testData.size());

    double ssTot = 0.0;
    double sumSqObs = 0.0;
    for (const auto& dp : testData)
    {
        float predicted = eval.evaluate(*expr, dp.variables, coeffMap);
        double resid = static_cast<double>(predicted) - static_cast<double>(dp.observed);
        sumSqResid += resid * resid;
        maxErr = std::max(maxErr, std::abs(predicted - dp.observed));

        double diff = static_cast<double>(dp.observed) - meanObs;
        ssTot += diff * diff;
        sumSqObs += static_cast<double>(dp.observed) * static_cast<double>(dp.observed);
    }

    m_testResult.rmse = static_cast<float>(std::sqrt(sumSqResid / static_cast<double>(testData.size())));
    m_testResult.maxError = maxErr;
    m_testResult.rSquared = CurveFitter::hasSpread(ssTot, sumSqObs)
        ? static_cast<float>(1.0 - sumSqResid / ssTot) : 1.0f;
    m_testResult.coefficients = m_trainResult.coefficients;

    m_hasValidation = true;
    m_statusMessage = "Validation complete. Train R2=" +
                      std::to_string(m_trainResult.rSquared) + " Test R2=" +
                      std::to_string(m_testResult.rSquared);
    m_statusTimer = 3.0f;
}

void Workbench::importCsv(const std::string& path)
{
    if (!m_selectedFormula)
    {
        m_statusMessage = "Select a formula before importing data.";
        m_statusTimer = 3.0f;
        return;
    }

    // One reader for both the GUI and benchmark mode (3D_E-0863), so a
    // file gives the same data points either way.
    std::string error;
    size_t skippedRows = 0;
    auto points = loadCsvDataset(path, error, &skippedRows);
    if (!points)
    {
        m_statusMessage = error;
        m_statusTimer = 3.0f;
        return;
    }
    // Import adds to the points already loaded, so several files can be
    // fitted together; the message says so, since synthetic data replaces.
    std::vector<DataPoint>& loaded = editData();
    const size_t before = loaded.size();
    loaded.insert(loaded.end(), points->begin(), points->end());

    m_statusMessage = "Imported " + std::to_string(points->size()) + " data points from CSV";
    m_statusMessage += before > 0
        ? ", added to " + std::to_string(before) + " already loaded."
        : ".";
    if (skippedRows > 0)
        m_statusMessage = "Warning: skipped " + std::to_string(skippedRows)
                        + " rows with a cell that is not a number or too few cells. "
                        + m_statusMessage;
    m_statusTimer = 3.0f;
    if (const std::string missing = listMissingInputs(); !missing.empty())
    {
        // The rows stay: the panels that look for a formula take any columns.
        m_statusMessage += " One or more rows have no value for " + missing + ", which '"
                         + m_selectedFormulaName + "' needs to be fitted.";
        m_statusTimer = 8.0f;
    }

    // W6 — now that data is loaded, re-evaluate the history seed
    // using the current dataset's meta-features. This may replace
    // the data-agnostic seed from selectFormula with a better-
    // matching one, or fall back to library defaults if no prior fit
    // is similar enough to justify seeding.
    reseedFromHistoryForCurrentData();

    rebuildVisualizationCache();
}

// ---------------------------------------------------------------------------
// openFileDialog  (Improvement #2)
// ---------------------------------------------------------------------------

void Workbench::openFileDialog()
{
    if (!m_selectedFormula)
    {
        m_statusMessage = "Select a formula before importing data.";
        m_statusTimer = 3.0f;
        return;
    }
    // One dialog: kdialog where it is installed, else zenity. `exec` makes the
    // dialog the process the job holds, so closing the Workbench closes it too.
    static const char* const command =
        "command -v kdialog >/dev/null 2>&1 && "
        "exec kdialog --getopenfilename ~ 'CSV Files (*.csv)' 2>/dev/null; "
        "exec zenity --file-selection --title='Select CSV File' "
        "--file-filter='CSV files|*.csv' 2>/dev/null";
    if (startFileDialog(command))
    {
        m_isLibraryDialog = false;
        m_fileDialogFormula = m_selectedFormulaName;
    }
}

void Workbench::openLibraryDialog()
{
    static const char* const command =
        "command -v kdialog >/dev/null 2>&1 && "
        "exec kdialog --getopenfilename ~ 'Formula libraries (*.json)' 2>/dev/null; "
        "exec zenity --file-selection --title='Open Formula Library' "
        "--file-filter='Formula libraries|*.json' 2>/dev/null";
    if (startFileDialog(command))
        m_isLibraryDialog = true;
}

bool Workbench::startFileDialog(const char* command)
{
    if (m_fileDialogJob.startCommand({"sh", "-c", command}))
        return true;
    m_statusMessage = "A file dialog is already open.";
    m_statusTimer = 3.0f;
    return false;
}

void Workbench::pollFileDialog()
{
    if (m_fileDialogJob.poll() != AsyncDriverJob::State::Done)
        return;

    const CapturedDriverOutput result = m_fileDialogJob.takeResult();
    constexpr int SHELL_COMMAND_NOT_FOUND = 127;
    if (!result.error.empty() || result.exit_code == SHELL_COMMAND_NOT_FOUND)
    {
        m_statusMessage = m_isLibraryDialog
            ? "Could not open file dialog. Start the Workbench with --library <file> instead."
            : "Could not open file dialog. Use the CSV path field instead.";
        m_statusTimer = 3.0f;
        return;
    }
    // Cancel prints nothing.
    std::string path = result.stdout_text;
    path.erase(path.find_last_not_of(" \t\r\n") + 1);
    if (path.empty())
        return;
    if (m_isLibraryDialog)
        openLibrary(path);
    else if (m_selectedFormulaName == m_fileDialogFormula)
        importCsv(path);
    else
        m_csvToConfirm = path;
}

void Workbench::openLibrary(const std::string& path)
{
    OpenedLibrary opened;
    opened.path = path;
    if (!loadLibraryFile(path, opened.formulas, opened.warning))
    {
        m_statusMessage = "Could not open the library: " + opened.warning + ".";
        m_statusTimer = 8.0f;
        return;
    }
    if (listWorkReplacedBy(opened.formulas).empty())
        addLibrary(opened);
    else
        m_libraryToConfirm = std::move(opened);
}

void Workbench::forgetUndoOf(const FormulaLibrary& replaced)
{
    if (replaced.findByName(m_selectedFormulaName) != nullptr)
    {
        // Every step holds coefficients of the selected formula.
        m_undoStack.clear();
        m_redoStack.clear();
        return;
    }
    for (std::deque<CoeffSnapshot>* steps : {&m_undoStack, &m_redoStack})
    {
        for (auto step = steps->begin(); step != steps->end();)
        {
            const size_t before = step->library.size();
            for (const FormulaDefinition* formula : replaced.getAll())
                step->library.erase(formula->name);
            // A preset that changed only replaced formulas has nothing left to undo.
            const bool isEmpty = before > 0 && step->library.empty();
            step = isEmpty ? steps->erase(step) : step + 1;
        }
    }
}

void Workbench::addLibrary(const OpenedLibrary& opened)
{
    for (const FormulaDefinition* formula : opened.formulas.getAll())
    {
        m_library.registerFormula(formula->clone());
        m_unexportedImports.erase(formula->name);  // the file holds it
    }
    forgetUndoOf(opened.formulas);

    if (opened.formulas.findByName(m_selectedFormulaName) != nullptr)
    {
        // Select the new formula of that name, with the file's values and the
        // data and bounds already set.
        std::vector<DataPoint> data = m_dataPoints.points();
        const bool isHandEdited = m_hasHandEditedData;
        std::map<std::string, CoeffBound> bounds = std::move(m_coeffBounds);
        const std::string plotted = m_plotVariable;
        const std::string weighted = m_fitEmphasis.variable;
        selectFormula(m_selectedFormulaName);
        editData() = std::move(data);
        // selectFormula() chose the first input for both.
        const auto keepInput = [this](std::string& choice, const std::string& before)
        {
            const auto& inputs = m_selectedFormula->inputs;
            if (std::any_of(inputs.begin(), inputs.end(), [&before](const FormulaInput& input)
                            { return input.type == FormulaValueType::FLOAT && input.name == before; }))
                choice = before;
        };
        keepInput(m_plotVariable, plotted);
        keepInput(m_fitEmphasis.variable, weighted);
        for (const auto& [name, bound] : bounds)
        {
            if (m_selectedFormula->coefficients.count(name) > 0)
                m_coeffBounds[name] = bound;
        }
        m_hasHandEditedData = isHandEdited;
        m_coefficients = m_selectedFormula->coefficients;
        m_startingCoefficients = m_coefficients;
        m_seededFromHistory = false;
        m_seededFromTimestamp.clear();
        m_seededSimilarity = 0.0f;
        rebuildVisualizationCache();
    }

    m_statusMessage = "Added " + std::to_string(opened.formulas.count()) + " formulas from " + opened.path + ".";
    if (!opened.warning.empty())
        m_statusMessage += " Warning: " + opened.warning + ".";
    m_statusTimer = 5.0f;
}

// ---------------------------------------------------------------------------
// generateSyntheticData  (Improvement #6: multi-variable sweep)
// ---------------------------------------------------------------------------

void Workbench::generateSyntheticData()
{
    if (!m_selectedFormula)
        return;

    const ExprNode* expr = m_selectedFormula->getExpression(QualityTier::FULL);
    if (!expr)
        return;

    ExpressionEvaluator eval;
    std::unordered_map<std::string, float> coeffMap(
        m_coefficients.begin(), m_coefficients.end());

    // Collect scalar inputs
    std::vector<const FormulaInput*> scalarInputs;
    for (const auto& inp : m_selectedFormula->inputs)
    {
        if (inp.type == FormulaValueType::FLOAT)
            scalarInputs.push_back(&inp);
    }

    if (scalarInputs.empty())
    {
        m_statusMessage = "No scalar input to sweep.";
        m_statusTimer = 3.0f;
        return;
    }

    std::vector<DataPoint>& points = editData();
    points.clear();
    m_hasHandEditedData = false;
    std::mt19937 rng(123);
    std::normal_distribution<float> noise(0.0f, m_syntheticNoise);

    int count = std::max(2, m_syntheticCount);
    points.reserve(static_cast<size_t>(count));

    if (m_multiVarSynthetic && scalarInputs.size() > 1)
    {
        // Multi-variable grid sweep (Improvement #6)
        // Compute samples per dimension so total is approximately m_syntheticCount
        int numVars = static_cast<int>(scalarInputs.size());
        int samplesPerDim = std::max(2, static_cast<int>(
            std::round(std::pow(static_cast<double>(count), 1.0 / numVars))));

        // Compute ranges for each variable
        struct VarRange
        {
            std::string name;
            float rangeMin;
            float rangeMax;
        };
        std::vector<VarRange> ranges;
        for (const auto* inp : scalarInputs)
        {
            float sweepMin = inp->defaultValue * 0.1f;
            float sweepMax = inp->defaultValue * 3.0f;
            if (sweepMax <= sweepMin)
            {
                sweepMin = 0.0f;
                sweepMax = 10.0f;
            }
            ranges.push_back({inp->name, sweepMin, sweepMax});
        }

        // Generate grid using multi-dimensional index iteration
        int totalPoints = 1;
        for (int d = 0; d < numVars; ++d)
            totalPoints *= samplesPerDim;

        // Cap at a reasonable maximum to avoid massive allocations
        totalPoints = std::min(totalPoints, 100000);

        for (int idx = 0; idx < totalPoints; ++idx)
        {
            DataPoint dp;
            // Set all variables to defaults
            for (const auto& inp : m_selectedFormula->inputs)
                dp.variables[inp.name] = inp.defaultValue;

            // Decode linear index into per-dimension indices
            int remaining = idx;
            for (int d = 0; d < numVars; ++d)
            {
                int dimIdx = remaining % samplesPerDim;
                remaining /= samplesPerDim;

                float t = static_cast<float>(dimIdx) /
                          static_cast<float>(samplesPerDim - 1);
                float val = ranges[d].rangeMin + t * (ranges[d].rangeMax - ranges[d].rangeMin);
                dp.variables[ranges[d].name] = val;
            }

            float predicted = eval.evaluate(*expr, dp.variables, coeffMap);
            dp.observed = predicted * (1.0f + noise(rng));
            points.push_back(dp);
        }

        m_statusMessage = "Generated " + std::to_string(totalPoints) +
                          " multi-variable synthetic data points (" +
                          std::to_string(samplesPerDim) + " per dimension).";
    }
    else
    {
        // Single-variable sweep (original behavior)
        const FormulaInput* sweepInput = scalarInputs[0];
        float sweepMin = sweepInput->defaultValue * 0.1f;
        float sweepMax = sweepInput->defaultValue * 3.0f;
        if (sweepMax <= sweepMin)
        {
            sweepMin = 0.0f;
            sweepMax = 10.0f;
        }

        for (int i = 0; i < count; ++i)
        {
            float t = static_cast<float>(i) / static_cast<float>(count - 1);
            float x = sweepMin + t * (sweepMax - sweepMin);

            DataPoint dp;
            // Set all variables to defaults first
            for (const auto& inp : m_selectedFormula->inputs)
                dp.variables[inp.name] = inp.defaultValue;
            dp.variables[sweepInput->name] = x;

            float val = eval.evaluate(*expr, dp.variables, coeffMap);
            dp.observed = val * (1.0f + noise(rng));
            points.push_back(dp);
        }

        m_statusMessage = "Generated " + std::to_string(count) + " synthetic data points.";
    }

    m_statusTimer = 3.0f;

    // W6 — apply data-shape-aware seed (see importCsv for rationale).
    reseedFromHistoryForCurrentData();

    rebuildVisualizationCache();
}

void Workbench::sampleReferenceCurve()
{
    if (!m_selectedFormula)
        return;
    const FormulaDefinition* reference = m_library.findByName(m_referenceFormula);
    if (!reference)
    {
        m_statusMessage = "Pick a reference formula first.";
        m_statusTimer = 3.0f;
        return;
    }

    std::map<std::string, InputSweep> sweeps;
    for (const auto& inp : reference->inputs)
    {
        if (inp.type != FormulaValueType::FLOAT)
            continue;
        const ReferenceSweepUi& ui = m_referenceSweeps[inp.name];
        InputSweep sweep;
        sweep.min = ui.min;
        sweep.max = ui.max;
        sweep.step = ui.step;
        sweep.count = std::max(2, m_syntheticCount);
        sweeps[inp.name] = sweep;
    }
    if (sweeps.empty())
    {
        m_statusMessage = "The reference formula has no scalar input to sweep.";
        m_statusTimer = 3.0f;
        return;
    }

    std::vector<DataPoint> samples;
    std::string cutShort;
    try
    {
        samples = sampleReferenceFormula(m_library, m_referenceFormula, sweeps, &cutShort);
    }
    catch (const std::exception& e)
    {
        m_statusMessage = std::string("Could not sample the reference curve: ") + e.what();
        m_statusTimer = 4.0f;
        return;
    }
    if (!cutShort.empty())
    {
        m_statusMessage = "Nothing was sampled: " + cutShort
                        + ". Lower Sample Count or raise an input's Step.";
        m_statusTimer = 6.0f;
        return;
    }
    if (samples.empty())
    {
        m_statusMessage = "The reference curve gave no samples.";
        m_statusTimer = 3.0f;
        return;
    }

    // Inputs the fitted formula reads that the reference does not sweep keep their defaults.
    for (DataPoint& dp : samples)
    {
        for (const auto& inp : m_selectedFormula->inputs)
        {
            if (inp.type == FormulaValueType::FLOAT && dp.variables.find(inp.name) == dp.variables.end())
                dp.variables[inp.name] = inp.defaultValue;
        }
    }

    editData() = std::move(samples);
    m_hasHandEditedData = false;
    m_statusMessage = "Sampled " + std::to_string(m_dataPoints.points().size()) + " points of '"
                    + m_referenceFormula + "'. Fit Coefficients fits '"
                    + m_selectedFormulaName + "' to them.";
    m_statusTimer = 4.0f;
    reseedFromHistoryForCurrentData();
    rebuildVisualizationCache();
}

void Workbench::exportFormula(const std::string& path)
{
    if (!m_selectedFormula)
    {
        m_statusMessage = "No formula selected.";
        m_statusTimer = 3.0f;
        return;
    }

    // Clone the formula with the fitted coefficients or, before a fit, the
    // starting values as the user left them ("Copy as C++" chooses the same way).
    FormulaDefinition exported = m_selectedFormula->clone();
    exported.coefficients = m_hasFitResult ? m_fitResult.coefficients : m_coefficients;
    if (m_hasFitResult)
    {
        exported.accuracy = m_fitResult.rSquared;
        exported.source = "Fitted by FormulaWorkbench";
    }

    // Save as JSON
    nlohmann::json j = nlohmann::json::array();
    j.push_back(exported.toJson());

    const AtomicWrite::Status written = AtomicWrite::writeFile(path, JsonDump::toText(j, 2));
    if (!AtomicWrite::wasWritten(written))
    {
        m_statusMessage = "Cannot write to: " + path;
        m_statusTimer = 3.0f;
        return;
    }

    m_statusMessage = "Exported formula to: " + path;
    m_statusTimer = 3.0f;
    m_isFitExported = m_hasFitResult;
    m_startingCoefficients = m_coefficients;
    m_exportedCoefficients = exported.coefficients;
    m_unexportedImports.erase(m_selectedFormulaName);

    // Phase 1 §3.1 of the self-learning loop — persist this fit to
    // .fit_history.json so future sessions can seed LM from it
    // (§3.2) and so the planned --self-benchmark rank-by-AIC flow
    // (§3.3) has data to work with. Only exported fits are recorded
    // — ephemeral in-session tweaking isn't worth polluting the
    // history with. A failure is shown in the status bar but doesn't
    // block the export.
    if (m_hasFitResult && !m_dataPoints.points().empty())
    {
        FitHistory history(".fit_history.json");
        if (!history.load())
        {
            // Damaged, or written by a newer Workbench: saving would replace
            // every fit in it with this one.
            m_statusMessage += ". The fit history file could not be read, so it was left "
                               "unchanged and this fit was not added to it.";
            m_statusTimer = 5.0f;
            return;
        }

        FitHistoryEntry entry;
        // ISO-8601 UTC timestamp, seconds resolution — matches the
        // audit tool's .audit_stats.json convention.
        {
            const auto now  = std::chrono::system_clock::now();
            const auto secs = std::chrono::system_clock::to_time_t(now);
            std::tm tm{};
            gmtime_r(&secs, &tm);
            char buf[32];
            std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
            entry.timestamp = buf;
        }
        entry.formula_name = m_selectedFormula->name;
        entry.data_hash    = FitHistory::hashDataset(m_dataPoints.points());
        entry.data_meta    = FitHistory::computeMeta(m_dataPoints.points());
        entry.coefficients = m_fitResult.coefficients;
        entry.r_squared    = m_fitResult.rSquared;
        entry.rmse         = m_fitResult.rmse;
        entry.aic          = m_fitDiagnostics.aic;
        entry.bic          = m_fitDiagnostics.bic;
        entry.iterations   = m_fitResult.iterations;
        entry.converged    = m_fitResult.converged;
        // W4 — only "exported" entries feed §3.2 seeding. A user
        // who unchecked "Remember for future seeding" gets the fit
        // logged but not used as a seed — the history remains
        // complete, just the selection query (lastExportedCoeffsFor)
        // skips it.
        entry.user_action  = m_rememberFitForSeeding ? "exported" : "discarded";

        history.record(entry);
        if (!history.save())
        {
            m_statusMessage += ". The fit history could not be saved.";
            m_statusTimer = 5.0f;
        }
    }
}

// ---------------------------------------------------------------------------
// batchFitCategory  (Improvement #8)
// ---------------------------------------------------------------------------

void Workbench::batchFitCategory()
{
    auto formulas = (m_categoryFilter == "All")
        ? m_library.getAll()
        : m_library.findByCategory(m_categoryFilter);

    if (formulas.empty())
    {
        m_statusMessage = "No formulas in category '" + m_categoryFilter + "'.";
        m_statusTimer = 3.0f;
        return;
    }

    struct BatchResult
    {
        std::string name;
        float rSquared;
        float aic;
        bool converged;
    };

    int totalFormulas = 0;
    int convergedCount = 0;
    float totalR2 = 0.0f;
    std::vector<std::string> failedNames;
    std::vector<BatchResult> batchResults;

    for (const auto* formula : formulas)
    {
        if (!formula || formula->coefficients.empty())
            continue;

        // Generate synthetic data for this formula
        const ExprNode* expr = formula->getExpression(QualityTier::FULL);
        if (!expr)
            continue;

        // Find a scalar variable to sweep
        const FormulaInput* sweepInput = nullptr;
        for (const auto& inp : formula->inputs)
        {
            if (inp.type == FormulaValueType::FLOAT)
            {
                sweepInput = &inp;
                break;
            }
        }
        if (!sweepInput)
            continue;

        float sweepMin = sweepInput->defaultValue * 0.1f;
        float sweepMax = sweepInput->defaultValue * 3.0f;
        if (sweepMax <= sweepMin)
        {
            sweepMin = 0.0f;
            sweepMax = 10.0f;
        }

        // Generate synthetic data
        ExpressionEvaluator eval;
        std::unordered_map<std::string, float> coeffMap(
            formula->coefficients.begin(), formula->coefficients.end());

        std::mt19937 rng(42);
        std::normal_distribution<float> noise(0.0f, 0.02f);

        constexpr int SYNTH_COUNT = 20;
        std::vector<DataPoint> synthData;
        for (int i = 0; i < SYNTH_COUNT; ++i)
        {
            float t = static_cast<float>(i) / 19.0f;
            float x = sweepMin + t * (sweepMax - sweepMin);

            DataPoint dp;
            for (const auto& inp : formula->inputs)
                dp.variables[inp.name] = inp.defaultValue;
            dp.variables[sweepInput->name] = x;

            float val = eval.evaluate(*expr, dp.variables, coeffMap);
            dp.observed = val * (1.0f + noise(rng));
            synthData.push_back(dp);
        }

        // Perturb initial coefficients slightly so fitting has work to do
        std::map<std::string, float> initialCoeffs = formula->coefficients;
        std::uniform_real_distribution<float> perturbDist(0.8f, 1.2f);
        for (auto& [cname, cval] : initialCoeffs)
            cval *= perturbDist(rng);

        // Run fit
        FitResult result = CurveFitter::fit(*formula, synthData, initialCoeffs,
                                            QualityTier::FULL, m_fitConfig);

        // Compute AIC for this formula
        float formulaAic = 0.0f;
        if (result.converged)
        {
            int n = SYNTH_COUNT;
            int k = static_cast<int>(result.coefficients.size());
            double sse = static_cast<double>(result.rmse) * result.rmse * n;
            if (sse > 0.0 && n > k + 1)
            {
                formulaAic = static_cast<float>(n * std::log(sse / n) + 2.0 * k);
            }
        }

        BatchResult br;
        br.name = formula->name;
        br.rSquared = result.rSquared;
        br.aic = formulaAic;
        br.converged = result.converged;
        batchResults.push_back(br);

        ++totalFormulas;
        if (result.converged)
        {
            ++convergedCount;
            totalR2 += result.rSquared;
        }
        else
        {
            failedNames.push_back(formula->name);
        }
    }

    // Sort converged results by AIC (ascending = better fit)
    std::sort(batchResults.begin(), batchResults.end(),
              [](const BatchResult& a, const BatchResult& b)
              {
                  // Converged results first, then sort by AIC ascending
                  if (a.converged != b.converged)
                      return a.converged;
                  return a.aic < b.aic;
              });

    // Build result message
    std::ostringstream msg;
    msg << "Batch fit: " << convergedCount << "/" << totalFormulas << " converged";
    if (convergedCount > 0)
    {
        msg << ", avg R2=" << std::fixed << std::setprecision(4)
            << (totalR2 / static_cast<float>(convergedCount));
    }
    if (!failedNames.empty())
    {
        msg << ". Failed: ";
        for (size_t i = 0; i < failedNames.size() && i < 5; ++i)
        {
            if (i > 0) msg << ", ";
            msg << failedNames[i];
        }
        if (failedNames.size() > 5)
            msg << " (+" << (failedNames.size() - 5) << " more)";
    }

    // Append AIC ranking for converged formulas
    if (!batchResults.empty())
    {
        msg << "\nAIC Ranking: ";
        int rank = 0;
        for (const auto& br : batchResults)
        {
            if (!br.converged)
                continue;
            if (rank > 0)
                msg << ", ";
            msg << br.name << " (AIC=" << std::fixed << std::setprecision(1) << br.aic << ")";
            ++rank;
            if (rank >= 5)
            {
                if (convergedCount > 5)
                    msg << " (+" << (convergedCount - 5) << " more)";
                break;
            }
        }
    }

    m_statusMessage = msg.str();
    m_statusTimer = 5.0f;
}

// ---------------------------------------------------------------------------
// Undo/Redo  (Improvement #9)
// ---------------------------------------------------------------------------

void Workbench::pushUndo(const std::string& desc)
{
    CoeffSnapshot snap;
    snap.values = m_coefficients;
    snap.description = desc;

    m_undoStack.push_back(snap);
    while (m_undoStack.size() > MAX_UNDO)
        m_undoStack.pop_front();

    // Clear redo stack on new action
    m_redoStack.clear();
}

std::map<std::string, Workbench::LibraryValues>
Workbench::libraryValuesOf(const std::vector<std::string>& names) const
{
    std::map<std::string, LibraryValues> values;
    for (const std::string& name : names)
    {
        if (const FormulaDefinition* formula = m_library.findByName(name))
            values[name] = {formula->coefficients, formula->source};
    }
    return values;
}

Workbench::CoeffSnapshot Workbench::swapIn(const CoeffSnapshot& snapshot)
{
    std::vector<std::string> changedFormulas;
    for (const auto& [name, values] : snapshot.library)
        changedFormulas.push_back(name);
    CoeffSnapshot replaced;
    replaced.values = m_coefficients;
    replaced.library = libraryValuesOf(changedFormulas);

    m_coefficients = snapshot.values;
    for (const auto& [name, values] : snapshot.library)
    {
        const FormulaDefinition* formula = m_library.findByName(name);
        if (!formula)
            continue;
        FormulaDefinition restored = formula->clone();
        restored.coefficients = values.coefficients;
        restored.source = values.source;
        m_library.registerFormula(std::move(restored));
        if (name == m_selectedFormulaName)
            dropFit();
    }
    return replaced;
}

void Workbench::undo()
{
    if (m_undoStack.empty())
        return;

    CoeffSnapshot current = swapIn(m_undoStack.back());
    current.description = "redo";
    m_redoStack.push_back(std::move(current));
    m_undoStack.pop_back();

    m_statusMessage = "Undo applied.";
    m_statusTimer = 1.5f;
}

void Workbench::redo()
{
    if (m_redoStack.empty())
        return;

    CoeffSnapshot current = swapIn(m_redoStack.back());
    current.description = "undo";
    m_undoStack.push_back(std::move(current));
    m_redoStack.pop_back();

    m_statusMessage = "Redo applied.";
    m_statusTimer = 1.5f;
}

// ---------------------------------------------------------------------------
// checkStability  (Improvement #10)
// ---------------------------------------------------------------------------

void Workbench::checkStability()
{
    m_stabilityWarnings.clear();

    if (!m_selectedFormula || !m_hasFitResult)
        return;

    const auto& coeffs = m_fitResult.coefficients;

    // Walk through the expression tree looking for risky patterns.
    // We approximate by checking coefficient values against known risky thresholds.
    for (const auto& [name, val] : coeffs)
    {
        float absVal = std::abs(val);

        // Check for very large values that could overflow in exp()
        if (absVal > 80.0f)
        {
            m_stabilityWarnings.push_back(
                "Coefficient '" + name + "' = " + std::to_string(val) +
                " is very large. May cause overflow in exp() operations.");
        }

        // Check for near-zero values that could appear in denominators
        if (absVal > 0.0f && absVal < 1e-6f)
        {
            m_stabilityWarnings.push_back(
                "Coefficient '" + name + "' = " + std::to_string(val) +
                " is near zero. May cause instability if used in a denominator.");
        }

        // Check for NaN or Inf
        if (std::isnan(val))
        {
            m_stabilityWarnings.push_back(
                "Coefficient '" + name + "' is NaN! Fitting may have diverged.");
        }
        if (std::isinf(val))
        {
            m_stabilityWarnings.push_back(
                "Coefficient '" + name + "' is Inf! Fitting diverged.");
        }
    }

    // Walk the expression tree for structural risks
    const ExprNode* expr = m_selectedFormula->getExpression(QualityTier::FULL);
    if (!expr)
        return;

    // Use a simple recursive lambda to detect risky patterns
    struct RiskChecker
    {
        const std::map<std::string, float>& coefficients;
        std::vector<std::string>& warnings;

        void check(const ExprNode& node)
        {
            if (node.type == ExprNodeType::BINARY_OP)
            {
                // Division where denominator is a coefficient near zero
                if (node.op == "/" && node.children.size() >= 2)
                {
                    const ExprNode& denom = *node.children[1];
                    if (denom.type == ExprNodeType::VARIABLE)
                    {
                        auto it = coefficients.find(denom.name);
                        if (it != coefficients.end() && std::abs(it->second) < 1e-4f)
                        {
                            warnings.push_back(
                                "Division by coefficient '" + denom.name +
                                "' which is near zero (" +
                                std::to_string(it->second) + ").");
                        }
                    }
                }

                // pow with large exponents
                if (node.op == "pow" && node.children.size() >= 2)
                {
                    const ExprNode& exponent = *node.children[1];
                    if (exponent.type == ExprNodeType::VARIABLE)
                    {
                        auto it = coefficients.find(exponent.name);
                        if (it != coefficients.end() && std::abs(it->second) > 20.0f)
                        {
                            warnings.push_back(
                                "Power with large exponent coefficient '" +
                                exponent.name + "' = " +
                                std::to_string(it->second) +
                                ". May cause extreme values.");
                        }
                    }
                }
            }

            if (node.type == ExprNodeType::UNARY_OP)
            {
                // exp of potentially large values
                if (node.op == "exp" && !node.children.empty())
                {
                    const ExprNode& arg = *node.children[0];
                    if (arg.type == ExprNodeType::VARIABLE)
                    {
                        auto it = coefficients.find(arg.name);
                        if (it != coefficients.end() && std::abs(it->second) > 20.0f)
                        {
                            warnings.push_back(
                                "exp() of large coefficient '" + arg.name +
                                "' = " + std::to_string(it->second) +
                                ". Risk of overflow.");
                        }
                    }
                }

                // sqrt of negative values
                if (node.op == "sqrt" && !node.children.empty())
                {
                    const ExprNode& arg = *node.children[0];
                    if (arg.type == ExprNodeType::VARIABLE)
                    {
                        auto it = coefficients.find(arg.name);
                        if (it != coefficients.end() && it->second < 0.0f)
                        {
                            warnings.push_back(
                                "sqrt() of negative coefficient '" + arg.name +
                                "' = " + std::to_string(it->second) + ".");
                        }
                    }
                }
            }

            // Recurse into children
            for (const auto& child : node.children)
            {
                if (child)
                    check(*child);
            }
        }
    };

    RiskChecker checker{coeffs, m_stabilityWarnings};
    checker.check(*expr);
}

// ---------------------------------------------------------------------------
// Visualization cache  (Improvement #3: quality tier comparison)
// ---------------------------------------------------------------------------

void Workbench::rebuildVisualizationCache()
{
    m_dataX.clear();
    m_dataY.clear();
    m_curveX.clear();
    m_curveY.clear();
    m_approxCurveY.clear();
    m_residuals.clear();
    m_curveHeldInputs.clear();
    m_plotCacheGuard.markBuilt(m_dataPoints.revision(), m_plotVariable, m_selectedFormulaName);

    if (!m_selectedFormula || m_dataPoints.points().empty() || m_plotVariable.empty())
        return;

    // Extract data point X/Y for scatter
    for (const auto& dp : m_dataPoints.points())
    {
        auto it = dp.variables.find(m_plotVariable);
        if (it != dp.variables.end())
        {
            m_dataX.push_back(it->second);
            m_dataY.push_back(dp.observed);
        }
    }

    if (!m_hasFitResult)
        return;

    // Build fitted curve
    const ExprNode* expr = m_selectedFormula->getExpression(QualityTier::FULL);
    if (!expr)
        return;

    ExpressionEvaluator eval;
    std::unordered_map<std::string, float> coeffMap(
        m_fitResult.coefficients.begin(), m_fitResult.coefficients.end());

    // Find X range from data
    if (m_dataX.empty())
        return;
    float xMin = *std::min_element(m_dataX.begin(), m_dataX.end());
    float xMax = *std::max_element(m_dataX.begin(), m_dataX.end());
    float padding = (xMax - xMin) * 0.05f;
    xMin -= padding;
    xMax += padding;

    // Sample 100 points for the curve
    constexpr int CURVE_SAMPLES = 100;
    m_curveX.reserve(CURVE_SAMPLES);
    m_curveY.reserve(CURVE_SAMPLES);

    // Build variable map once, update sweep variable per sample
    ExpressionEvaluator::VariableMap vars;
    for (const auto& inp : m_selectedFormula->inputs)
        vars[inp.name] = inp.defaultValue;
    const std::vector<HeldInput> held =
        heldInputsForCurve(*m_selectedFormula, m_dataPoints.points(), m_plotVariable);
    for (const HeldInput& input : held)
        vars[input.name] = input.value;
    m_curveHeldInputs = describeHeldInputs(held);

    for (int i = 0; i < CURVE_SAMPLES; ++i)
    {
        float t = static_cast<float>(i) / static_cast<float>(CURVE_SAMPLES - 1);
        float x = xMin + t * (xMax - xMin);
        vars[m_plotVariable] = x;

        float y = eval.evaluate(*expr, vars, coeffMap);
        m_curveX.push_back(x);
        m_curveY.push_back(y);
    }

    // Quality tier comparison (Improvement #3).
    // Reuse the same `vars` map as the main curve loop — rebuilding it every
    // iteration inside a 100-sample loop was pure overhead, and the shadowed
    // inner name was confusing enough that a reader could wrongly assume the
    // two loops observed independent state.
    if (m_showQualityComparison)
    {
        const ExprNode* approxExpr =
            m_selectedFormula->getExpression(QualityTier::APPROXIMATE);
        if (approxExpr)
        {
            m_approxCurveY.reserve(CURVE_SAMPLES);
            for (int i = 0; i < CURVE_SAMPLES; ++i)
            {
                vars[m_plotVariable] = m_curveX[i];
                float y = eval.evaluate(*approxExpr, vars, coeffMap);
                m_approxCurveY.push_back(y);
            }
        }
    }

    // Compute residuals at data points. Filter identically to the m_dataX
    // extraction above (line 1860-1868): only include points that have the
    // current plot variable. Prior to this fix the residual loop iterated
    // ALL data points, so m_residuals could drift out of sync with m_dataX
    // whenever any point lacked m_plotVariable — displaying residuals
    // against the wrong X values. (AUDIT.md §H10 / FIXPLAN E2.)
    for (const auto& dp : m_dataPoints.points())
    {
        auto it = dp.variables.find(m_plotVariable);
        if (it == dp.variables.end())
            continue;
        float predicted = eval.evaluate(*expr, dp.variables, coeffMap);
        m_residuals.push_back(dp.observed - predicted);
    }

    // Invariant: after filtering identically, counts must agree. Guards
    // against a future edit reintroducing the drift.
    assert(m_residuals.size() == m_dataX.size() &&
           "residual count must match filtered m_dataX count");
}

// ---------------------------------------------------------------------------
// §3.6 GUI — LLM-ranked formula shortlist panel.
//
// Two pieces: `runLlmSuggestions()` writes the dataset to a temp CSV, dumps
// the library as JSON and starts the Python driver on m_suggestionsJob, which
// runs it on a worker thread. `renderSuggestionsPanel()` is the ImGui face
// (Run button + status line + scrollable markdown) and takes the job's output
// into m_suggestionsOutput once it is done.
// ---------------------------------------------------------------------------

void Workbench::runLlmSuggestions()
{
    m_suggestionsOutput.clear();
    m_suggestionsError.clear();

    // Pre-flight: need a dataset to rank against. No silent fallback
    // to synthetic data here — the whole point of the panel is to
    // reason about the user's real data, and a suggestion based on
    // synthetic points would be misleading.
    if (m_dataPoints.points().empty())
    {
        m_suggestionsError = "No data points to rank against. "
                             "Load a CSV or generate synthetic data first.";
        return;
    }

    // Locate the Python driver before writing anything. If it's
    // missing, surface the install path in the panel so the user
    // can diagnose without leaving the Workbench.
    const std::string script = findDriverScriptPath("llm_rank.py");
    if (script.empty())
    {
        m_suggestionsError =
            "llm_rank.py not found. Expected at "
            "tools/formula_workbench/scripts/llm_rank.py relative to the "
            "executable or source tree.";
        return;
    }

    if (m_suggestionsJob.isRunning())
    {
        m_suggestionsError = "A previous suggestion run is still in flight.";
        return;
    }
    removeTempCsv(m_suggestionsCsv);
    // The driver takes a path, so the data goes to it as a file.
    m_suggestionsCsv = writePrivateTempFile("workbench_suggest", ".csv",
                                            datasetToCsv(m_dataPoints.points()));
    if (m_suggestionsCsv.empty())
    {
        m_suggestionsError = "Cannot write temp CSV in the temp folder.";
        return;
    }
    const std::string csvPath = m_suggestionsCsv;
    const std::string libJson = libraryToJsonString(m_library);
    const std::vector<std::string> driverArgs{csvPath};

    // W1 (1.10.0): driver call runs on a worker thread via
    // ``AsyncDriverJob``. The result is drained in
    // ``renderSuggestionsPanel`` each frame once the job transitions
    // to ``Done``. If a previous run is still in flight, ``start``
    // returns false and we surface that to the user — the UI button
    // is already disabled in this case, so this is belt-and-braces.
    if (!m_suggestionsJob.start(script, driverArgs, libJson))
    {
        removeTempCsv(m_suggestionsCsv);
        m_suggestionsError = "A previous suggestion run is still in flight.";
        return;
    }
    // The temp CSV is deleted when the job finishes (renderSuggestionsPanel).
}

void Workbench::renderSuggestionsPanel()
{
    ImGui::Begin("Suggestions (LLM)");

    // W1 (1.10.0): drain the async job once per frame. If the worker
    // finished since last frame, pull the CapturedDriverOutput and
    // populate the panel's output / error strings. Must happen before
    // the button / status block so the UI reflects the latest state
    // in the same frame the result lands.
    if (m_suggestionsJob.poll() == AsyncDriverJob::State::Done)
    {
        const auto result = m_suggestionsJob.takeResult();
        removeTempCsv(m_suggestionsCsv);
        m_suggestionsError = llmRankFailureMessage(result);
        if (m_suggestionsError.empty())
        {
            m_suggestionsOutput       = result.stdout_text;
            m_suggestionsBlocks.clear();   // force re-parse on next frame
        }
    }

    ImGui::TextWrapped(
        "Rank which library formulas are most physically plausible for "
        "the current dataset. Needs ANTHROPIC_API_KEY in the environment "
        "and the `anthropic` Python SDK. The LLM stays advisory — the "
        "fitter still does the actual fit.");
    ImGui::Separator();

    const bool isRunning = m_suggestionsJob.isRunning();
    const bool canRun    = !isRunning && !m_dataPoints.points().empty();

    if (!canRun)
        ImGui::BeginDisabled();
    if (ImGui::Button("Suggest Formulas", ImVec2(200, 32)))
    {
        runLlmSuggestions();
    }
    if (!canRun)
        ImGui::EndDisabled();

    if (isRunning)
    {
        ImGui::SameLine();
        ImGui::Text("running %.1fs…", m_suggestionsJob.elapsedSeconds());
    }
    else if (m_dataPoints.points().empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(load data first)");
    }

    if (!m_suggestionsError.empty())
    {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.5f, 0.5f, 1.0f));
        ImGui::TextWrapped("%s", m_suggestionsError.c_str());
        ImGui::PopStyleColor();
    }

    if (!m_suggestionsOutput.empty())
    {
        ImGui::Separator();
        ImGui::Checkbox("Show raw markdown", &m_suggestionsShowRaw);
        ImGui::SameLine();
        ImGui::TextDisabled("(toggle to copy-paste or debug)");
        ImGui::Spacing();

        if (m_suggestionsShowRaw)
        {
            // Raw mode: the old read-only buffer, handy when the user
            // wants to select-all and paste into another document or
            // diff against a previous run.
            ImVec2 avail = ImGui::GetContentRegionAvail();
            ImGui::InputTextMultiline("##suggestions_raw",
                                      m_suggestionsOutput.data(),
                                      m_suggestionsOutput.size() + 1,
                                      avail, ImGuiInputTextFlags_ReadOnly);
        }
        else
        {
            // W3 (1.13.0): rendered markdown — headings coloured,
            // pipe-tables turned into real ImGui tables, inline
            // backticks highlighted in cyan. Parsed lazily once per
            // new driver output; the Done-path clears the cache so
            // a fresh run is always re-parsed.
            if (m_suggestionsBlocks.empty())
            {
                m_suggestionsBlocks =
                    markdown::parseMarkdown(m_suggestionsOutput);
            }
            ImGui::BeginChild("##suggestions_rendered",
                              ImGui::GetContentRegionAvail(),
                              false);
            markdown::renderMarkdownBlocks(m_suggestionsBlocks);
            ImGui::EndChild();
        }
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// §3.5 GUI — "Discover via PySR" panel (W2, 1.11.0)
// ---------------------------------------------------------------------------
// Shells out to scripts/pysr_driver.py via AsyncDriverJob. Unlike the
// LLM Suggestions panel, a PySR run can take minutes, so this panel
// exercises the W2 additions to AsyncDriverJob: drainStdoutChunk for
// live progress and cancel() for user-initiated termination.
//
// Output contract (pysr_driver.py): markdown header + table, then a
// ```json fenced block containing {equations: [...]}. We display the
// raw stream while running, then parse the JSON tail into
// m_pysrEquations on Done and render as a sortable ImGui table.
// ---------------------------------------------------------------------------

namespace
{

// The driver writes null for a number that is not finite.
float readPySRNumber(const nlohmann::json& equation, const char* key)
{
    const auto it = equation.find(key);
    return it != equation.end() && it->is_number() ? it->get<float>()
                                                   : std::numeric_limits<float>::quiet_NaN();
}

// Extract the {"equations": [...]}-shaped JSON from the last ```json
// fence in the driver's stdout. Returns nullopt when the fence isn't
// present (run cancelled before completion, or driver errored).
std::optional<std::vector<Workbench::PySREquation>> parsePySRJsonTail(
    const std::string& stdoutText)
{
    const std::string openFence  = "```json";
    const std::string closeFence = "```";
    const auto openPos = stdoutText.rfind(openFence);
    if (openPos == std::string::npos)
        return std::nullopt;

    const auto contentStart = openPos + openFence.size();
    const auto closePos = stdoutText.find(closeFence, contentStart);
    if (closePos == std::string::npos)
        return std::nullopt;

    const std::string payload = stdoutText.substr(
        contentStart, closePos - contentStart);

    try
    {
        const auto root = nlohmann::json::parse(payload);
        if (!root.contains("equations") || !root["equations"].is_array())
            return std::nullopt;

        std::vector<Workbench::PySREquation> out;
        for (const auto& eq : root["equations"])
        {
            Workbench::PySREquation row;
            row.complexity = eq.value("complexity", 0);
            row.loss       = readPySRNumber(eq, "loss");
            row.score      = readPySRNumber(eq, "score");
            row.equation   = eq.value("equation", std::string{});
            out.push_back(std::move(row));
        }
        return out;
    }
    catch (const nlohmann::json::exception&)
    {
        // Driver emitted something that looked like JSON but wasn't
        // parseable (a truncated stream, say). The caller says so; the raw
        // stream stays visible so the user can still diagnose.
        return std::nullopt;
    }
}

// Orders two numbers of the leaderboard. A NaN goes last either way, so
// std::sort gets the strict order it needs.
bool numberRanksBefore(float a, float b, bool ascending)
{
    if (std::isnan(a) || std::isnan(b))
        return !std::isnan(a) && std::isnan(b);
    return ascending ? a < b : a > b;
}

} // namespace

void Workbench::sortPySREquations(int column, bool ascending)
{
    std::sort(m_pysrEquations.begin(), m_pysrEquations.end(),
              [column, ascending](const PySREquation& a, const PySREquation& b)
              {
                  switch (column)
                  {
                      case 0:
                          return ascending ? a.complexity < b.complexity
                                           : a.complexity > b.complexity;
                      case 1:
                          return numberRanksBefore(a.loss, b.loss, ascending);
                      case 2:
                          return numberRanksBefore(a.score, b.score, ascending);
                      default:
                          return ascending ? a.equation < b.equation
                                           : a.equation > b.equation;
                  }
              });
}

void Workbench::takePySRResult(const CapturedDriverOutput& result)
{
    // Make sure any final chunk emitted between the last drain
    // and Done lands in the panel. The result's stdout_text holds
    // the COMPLETE stream, including what was already drained, so
    // it replaces the panel text when longer rather than being
    // appended to it.
    if (result.stdout_text.size() > m_pysrStreamingOutput.size())
        m_pysrStreamingOutput = result.stdout_text;

    if (const std::string failure = pysrFailureMessage(result); !failure.empty())
        m_pysrError = failure;

    if (auto parsed = parsePySRJsonTail(m_pysrStreamingOutput))
    {
        m_pysrEquations = std::move(*parsed);
        m_hasUnusedPysrResult = !m_pysrEquations.empty();
    }
    else if (m_pysrError.empty())
    {
        m_pysrError = "The run finished, but its list of equations could not be read. "
                      "The raw output below shows what PySR found.";
    }
}

void Workbench::runPySR()
{
    m_pysrStreamingOutput.clear();
    m_pysrError.clear();
    m_pysrEquations.clear();
    m_hasUnusedPysrResult = false;

    if (m_dataPoints.points().empty())
    {
        m_pysrError = "No data points to discover against. "
                      "Load a CSV or generate synthetic data first.";
        return;
    }

    const std::string script = findDriverScriptPath("pysr_driver.py");
    if (script.empty())
    {
        m_pysrError =
            "pysr_driver.py not found. Expected at "
            "tools/formula_workbench/scripts/pysr_driver.py relative to the "
            "executable or source tree.";
        return;
    }

    if (m_pysrJob.isRunning())
    {
        m_pysrError = "A previous PySR run is still in flight.";
        return;
    }
    removeTempCsv(m_pysrCsv);
    m_pysrCsv = writePrivateTempFile("workbench_pysr", ".csv",
                                     datasetToCsv(m_dataPoints.points()));
    if (m_pysrCsv.empty())
    {
        m_pysrError = "Cannot write temp CSV in the temp folder.";
        return;
    }
    const std::string csvPath = m_pysrCsv;
    const std::vector<std::string> driverArgs{
        csvPath,
        "--niterations",    std::to_string(m_pysrNiterations),
        "--max-complexity", std::to_string(m_pysrMaxComplexity),
    };

    if (!m_pysrJob.start(script, driverArgs, {}))
    {
        removeTempCsv(m_pysrCsv);
        m_pysrError = "A previous PySR run is still in flight.";
        return;
    }
}

// ---------------------------------------------------------------------------
// W2c — import a PySR equation row as a FormulaLibrary entry
// ---------------------------------------------------------------------------
//
// The parsed ExprNode is the FULL-tier expression. APPROXIMATE/LUT tiers
// are left unset — imports default to a single-tier formula; the user can
// add cheaper tiers later via the template editor. Coefficients are empty
// because PySR bakes its discovered constants directly into the
// expression tree as LITERAL nodes.

bool Workbench::importPySREquationAsLibrary(const PySREquation& eq)
{
    pysr::ParseResult parsed = pysr::parseExpression(eq.equation);
    if (!parsed.tree)
    {
        m_pysrError = "Import failed: " + parsed.error
                    + " (equation: " + eq.equation + ")";
        return false;
    }

    // Build a unique name: "pysr_<YYYYMMDDHHMMSS>_c<complexity>". If a
    // library entry already uses that name (user clicked Import twice
    // in the same second), append a disambiguating suffix so the second
    // click doesn't silently overwrite the first.
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char tsbuf[32] = {};
    std::strftime(tsbuf, sizeof(tsbuf), "%Y%m%d%H%M%S", &tm);

    std::string name = "pysr_" + std::string(tsbuf)
                     + "_c" + std::to_string(eq.complexity);
    int suffix = 0;
    while (m_library.findByName(name) != nullptr)
    {
        ++suffix;
        name = "pysr_" + std::string(tsbuf)
             + "_c" + std::to_string(eq.complexity)
             + "_" + std::to_string(suffix);
    }

    FormulaDefinition def;
    def.name        = name;
    def.category    = "imported";
    def.description = "Imported from PySR (complexity " +
                      std::to_string(eq.complexity) +
                      ", loss " + std::to_string(eq.loss) +
                      "): " + eq.equation;
    def.output      = {FormulaValueType::FLOAT, ""};
    def.accuracy    = 0.0f;
    def.source      = "PySR symbolic regression, " + std::string(tsbuf);

    // Each referenced variable becomes an input. The workbench writes
    // inputs in alphabetical order to the driver's CSV; PySR's
    // variable_names are preserved through the driver's JSON tail,
    // so what the parser saw are those same names.
    for (const auto& varName : parsed.variables)
    {
        FormulaInput in;
        in.name         = varName;
        in.type         = FormulaValueType::FLOAT;
        in.unit         = "";
        in.defaultValue = 0.0f;
        def.inputs.push_back(std::move(in));
    }

    def.expressions[QualityTier::FULL] = std::move(parsed.tree);

    m_library.registerFormula(std::move(def));
    m_unexportedImports.insert(name);
    m_hasUnusedPysrResult = false;
    m_statusMessage = "Imported PySR formula as '" + name + "'.";
    m_statusTimer = 3.0f;
    m_pysrError.clear();
    return true;
}

void Workbench::renderPySRPanel()
{
    ImGui::Begin("Discover via PySR");

    // Drain streaming bytes every frame so the panel reflects
    // the child's progress in real time. drainStdoutChunk is a
    // mutex-protected swap, so the cost is bounded per-frame.
    const std::string chunk = m_pysrJob.drainStdoutChunk();
    if (!chunk.empty())
        m_pysrStreamingOutput += chunk;

    // Transition to Done once the worker reports it. Also parse the
    // JSON tail into m_pysrEquations at this point — we only try
    // once per run, so repeatedly re-parsing on subsequent frames
    // is wasted work.
    if (m_pysrJob.poll() == AsyncDriverJob::State::Done)
    {
        const auto result = m_pysrJob.takeResult();
        removeTempCsv(m_pysrCsv);
        takePySRResult(result);
    }

    ImGui::TextWrapped(
        "Symbolic regression via PySR. Searches for an analytic "
        "formula that fits the current dataset. Runs can take tens "
        "of seconds to minutes depending on niterations and "
        "max-complexity.");
    ImGui::Separator();

    // Tuning knobs. Disabled mid-run to avoid the "what args did
    // this run actually use?" ambiguity — the sliders reflect the
    // NEXT run, so editing them while one is in flight would be
    // misleading.
    const bool isRunning = m_pysrJob.isRunning();
    if (isRunning)
        ImGui::BeginDisabled();
    ImGui::SliderInt("niterations",    &m_pysrNiterations,    5, 200);
    ImGui::SliderInt("max-complexity", &m_pysrMaxComplexity,  5, 40);
    if (isRunning)
        ImGui::EndDisabled();

    ImGui::Separator();

    const bool canRun = !isRunning && !m_dataPoints.points().empty();
    if (!canRun)
        ImGui::BeginDisabled();
    if (ImGui::Button("Discover via PySR", ImVec2(200, 32)))
    {
        runPySR();
    }
    if (!canRun)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (!isRunning)
        ImGui::BeginDisabled();
    if (ImGui::Button("Cancel", ImVec2(100, 32)))
    {
        m_pysrJob.cancel();
    }
    if (!isRunning)
        ImGui::EndDisabled();

    if (isRunning)
    {
        ImGui::SameLine();
        ImGui::Text("running %.1fs…", m_pysrJob.elapsedSeconds());
    }
    else if (m_dataPoints.points().empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(load data first)");
    }

    if (!m_pysrError.empty())
    {
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.5f, 0.5f, 1.0f));
        ImGui::TextWrapped("%s", m_pysrError.c_str());
        ImGui::PopStyleColor();
    }

    // Leaderboard — populated post-Done from the JSON tail. Shown
    // alongside the raw stream, not instead of it, so the user can
    // still see PySR's human-readable header.
    if (!m_pysrEquations.empty())
    {
        ImGui::Separator();
        ImGui::Text("Discovered equations (%zu):",
                    m_pysrEquations.size());

        constexpr ImGuiTableFlags tableFlags =
            ImGuiTableFlags_Borders
            | ImGuiTableFlags_RowBg
            | ImGuiTableFlags_Sortable
            | ImGuiTableFlags_SortMulti
            | ImGuiTableFlags_ScrollY;
        const ImVec2 tableSize(0.0f, 180.0f);
        if (ImGui::BeginTable("##pysr_leaderboard", 5,
                              tableFlags, tableSize))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Complexity",
                                    ImGuiTableColumnFlags_DefaultSort
                                    | ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn("Loss",
                                    ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn("Score",
                                    ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableSetupColumn("Equation",
                                    ImGuiTableColumnFlags_WidthStretch);
            // Import column is not sortable — sort would move the
            // buttons around under the user's cursor as they scan
            // the leaderboard, which is just disorienting.
            ImGui::TableSetupColumn("Import",
                                    ImGuiTableColumnFlags_NoSort
                                    | ImGuiTableColumnFlags_WidthFixed, 90.0f);
            ImGui::TableHeadersRow();

            if (ImGuiTableSortSpecs* sortSpecs = ImGui::TableGetSortSpecs())
            {
                if (sortSpecs->SpecsDirty && sortSpecs->SpecsCount > 0)
                {
                    const auto& s = sortSpecs->Specs[0];
                    sortPySREquations(s.ColumnIndex,
                                      s.SortDirection == ImGuiSortDirection_Ascending);
                    sortSpecs->SpecsDirty = false;
                }
            }

            // Row-index counter used to make each Import button's
            // ImGui ID unique — two equations with identical
            // (complexity, loss, score, equation) would otherwise
            // collide on the "Import" label alone.
            int rowIndex = 0;
            for (const auto& eq : m_pysrEquations)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%d", eq.complexity);
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.4g", eq.loss);
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%.4g", eq.score);
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(eq.equation.c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::PushID(rowIndex);
                if (ImGui::SmallButton("Import"))
                {
                    importPySREquationAsLibrary(eq);
                }
                ImGui::PopID();
                ++rowIndex;
            }
            ImGui::EndTable();
        }

        ImGui::TextDisabled(
            "Import adds the row as a new entry under category "
            "'imported'. Unknown-function rows (e.g. `square(x0)`) "
            "are rejected with an error.");
    }

    if (!m_pysrStreamingOutput.empty())
    {
        ImGui::Separator();
        ImGui::TextDisabled("Raw PySR output:");
        ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::InputTextMultiline("##pysr_raw",
                                  m_pysrStreamingOutput.data(),
                                  m_pysrStreamingOutput.size() + 1,
                                  avail, ImGuiInputTextFlags_ReadOnly);
    }

    ImGui::End();
}

// ---------------------------------------------------------------------------
// Phase 9E — Node editor panel lifecycle + render delegation.
// ---------------------------------------------------------------------------

void Workbench::initializeGui()
{
    // Persist node-editor layout alongside ImGui.ini so designers keep
    // their canvas pan/zoom between sessions. Workbench writes to CWD by
    // convention; users running outside the tool directory fall back to
    // the library default (no persistence).
    m_nodeEditorPanel.initialize("formula_node_editor.json");
}

void Workbench::shutdownGui()
{
    // MUST run before ImGui::DestroyContext so ed::DestroyEditor doesn't
    // dereference torn-down ImGui state — see NodeEditorWidget::shutdown.
    m_nodeEditorPanel.shutdown();
}

void Workbench::renderNodeEditor()
{
    m_nodeEditorPanel.draw();
}

} // namespace Vestige
