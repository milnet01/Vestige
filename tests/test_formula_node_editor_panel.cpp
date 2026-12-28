// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_formula_node_editor_panel.cpp
/// @brief Headless tests for the Phase 9E FormulaNodeEditorPanel — covers
/// the sampler pipeline (graph → ExprNode → evaluated curve) and the
/// template-loading round-trip, and the drawn panel driven by a mouse in an
/// ImGui context with no window.
///
/// These tests guard three roadmap behaviours in Phase 9E (Formula Node
/// Editor section):
///   1. Drag/click-loading a PhysicsTemplates entry produces a non-trivial
///      NodeGraph.
///   2. The output-node curve preview evaluates correctly over a sweep of
///      the first input variable (monotonic for monotonic templates).
///   3. Broken inputs (empty graph, no output node, undeclared variable)
///      never throw — they surface as `FormulaCurveSample::error`.
#include "formula_node_editor_panel.h"

#include "formula/node_graph.h"
#include "formula/physics_templates.h"
#include "imgui_panel_helpers.h"

#include <gtest/gtest.h>
#include <implot.h>

#include <cstring>
#include <string>

using namespace Vestige;

namespace
{

/// @brief Build a NodeGraph for a template by its factory's `name` field.
NodeGraph graphForTemplate(const std::string& templateName)
{
    auto all = PhysicsTemplates::createAll();
    for (const auto& def : all)
    {
        if (def.name == templateName)
        {
            const ExprNode* expr = def.getExpression(QualityTier::FULL);
            if (!expr) return {};
            return NodeGraph::fromExpressionTree(*expr);
        }
    }
    return {};
}

std::unordered_map<std::string, float>
bindingsFor(const std::string& templateName)
{
    std::unordered_map<std::string, float> out;
    auto all = PhysicsTemplates::createAll();
    for (const auto& def : all)
    {
        if (def.name == templateName)
        {
            for (const auto& in : def.inputs)
            {
                out[in.name] = in.defaultValue;
            }
            for (const auto& [name, value] : def.coefficients)
            {
                out[name] = value;
            }
            break;
        }
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// findOutputNodeId
// ---------------------------------------------------------------------------

TEST(FormulaNodeEditorSampler, OutputNodeIsPresentAfterFromExpressionTree)
{
    NodeGraph g = graphForTemplate("ease_in_sine");
    ASSERT_GT(g.nodeCount(), 1u)
        << "ease_in_sine should produce >1 node via fromExpressionTree";
    EXPECT_NE(findOutputNodeId(g), 0u);
}

TEST(FormulaNodeEditorSampler, EmptyGraphHasNoOutputNode)
{
    NodeGraph g;
    EXPECT_EQ(findOutputNodeId(g), 0u);
}

// ---------------------------------------------------------------------------
// sampleFormulaCurve — behaviour
// ---------------------------------------------------------------------------

TEST(FormulaNodeEditorSampler, EmptyGraphReportsError)
{
    NodeGraph g;
    auto sample = sampleFormulaCurve(g, "", 0.0f, 1.0f, 16, {});
    EXPECT_TRUE(sample.xs.empty());
    EXPECT_TRUE(sample.ys.empty());
    EXPECT_FALSE(sample.error.empty());
}

TEST(FormulaNodeEditorSampler, MissingOutputNodeReportsError)
{
    // Build a graph with a single variable node but no output node — this
    // is an unusual state (fromExpressionTree always adds one), but tests
    // the error path for code that mutates the graph directly.
    NodeGraph g;
    g.addNode(NodeGraph::createVariableNode("x"));

    auto sample = sampleFormulaCurve(g, "", 0.0f, 1.0f, 16, {});
    EXPECT_TRUE(sample.xs.empty());
    EXPECT_FALSE(sample.error.empty());
}

TEST(FormulaNodeEditorSampler, EaseInSineProducesMonotonicCurve)
{
    // ease_in_sine is 1 - cos(x * pi/2). Over x in [0,1], dy/dx >= 0 and
    // y(0) = 0, y(1) = 1 — a reliable monotonicity check.
    NodeGraph g = graphForTemplate("ease_in_sine");
    ASSERT_GT(g.nodeCount(), 0u);

    const auto binds = bindingsFor("ease_in_sine");
    auto sample = sampleFormulaCurve(g, "", 0.0f, 1.0f, 32, binds);

    ASSERT_TRUE(sample.error.empty()) << sample.error;
    ASSERT_EQ(sample.xs.size(), 32u);
    ASSERT_EQ(sample.ys.size(), 32u);

    // First and last samples match the analytical endpoints.
    EXPECT_NEAR(sample.ys.front(), 0.0f, 1e-4f);
    EXPECT_NEAR(sample.ys.back(),  1.0f, 1e-4f);

    // Monotone non-decreasing.
    for (std::size_t i = 1; i < sample.ys.size(); ++i)
    {
        EXPECT_GE(sample.ys[i], sample.ys[i - 1] - 1e-5f)
            << "ease_in_sine non-monotonic at i=" << i
            << " (" << sample.ys[i - 1] << " → " << sample.ys[i] << ")";
    }
}

TEST(FormulaNodeEditorSampler, AutoPicksFirstVariableWhenNoneRequested)
{
    // aerodynamic_drag is 0.5 * Cd * airDensity * surfaceArea * vDotN, so
    // Cd is the first variable in the tree.
    NodeGraph g = graphForTemplate("aerodynamic_drag");
    ASSERT_GT(g.nodeCount(), 0u);

    const auto binds = bindingsFor("aerodynamic_drag");
    auto sample = sampleFormulaCurve(g, "", 0.0f, 2.0f, 8, binds);

    ASSERT_TRUE(sample.error.empty()) << sample.error;
    EXPECT_EQ(sample.sweepVariable, "Cd");
}

TEST(FormulaNodeEditorSampler, HonoursExplicitSweepVariable)
{
    NodeGraph g = graphForTemplate("aerodynamic_drag");
    ASSERT_GT(g.nodeCount(), 0u);

    const auto binds = bindingsFor("aerodynamic_drag");
    // Sweep vDotN (an actual input, not a coefficient) and confirm the
    // sampler reports the exact name back.
    auto sample = sampleFormulaCurve(g, "vDotN", 0.0f, 10.0f, 8, binds);

    ASSERT_TRUE(sample.error.empty()) << sample.error;
    EXPECT_EQ(sample.sweepVariable, "vDotN");

    // F = 0.5 * Cd * rho * A * vDotN → y is linear in vDotN. Check linearity.
    ASSERT_EQ(sample.ys.size(), 8u);
    const float slope = (sample.ys.back() - sample.ys.front()) /
                        (sample.xs.back() - sample.xs.front());
    EXPECT_GT(slope, 0.0f) << "a constant is linear too";
    for (std::size_t i = 0; i < sample.ys.size(); ++i)
    {
        const float expected = sample.ys.front() +
                               slope * (sample.xs[i] - sample.xs.front());
        EXPECT_NEAR(sample.ys[i], expected, 1e-3f);
    }
}

TEST(FormulaNodeEditorSampler, UnknownSweepVariableFallsBackToAuto)
{
    // An explicit sweep variable that doesn't appear in the tree should
    // silently fall back to auto-picking the first variable rather than
    // erroring — the UI's sweep combo can hold a stale selection from a
    // previous template.
    NodeGraph g = graphForTemplate("ease_in_sine");
    ASSERT_GT(g.nodeCount(), 0u);

    const auto binds = bindingsFor("ease_in_sine");
    auto sample = sampleFormulaCurve(g, "nonexistent_var",
                                     0.0f, 1.0f, 8, binds);

    ASSERT_TRUE(sample.error.empty()) << sample.error;
    EXPECT_FALSE(sample.sweepVariable.empty());
    EXPECT_NE(sample.sweepVariable, "nonexistent_var");
}

TEST(FormulaNodeEditorSampler, SampleCountIsClamped)
{
    NodeGraph g = graphForTemplate("ease_in_sine");
    ASSERT_GT(g.nodeCount(), 0u);

    const auto binds = bindingsFor("ease_in_sine");

    // 0 samples → clamped to minimum 2.
    auto tiny = sampleFormulaCurve(g, "", 0.0f, 1.0f, 0, binds);
    EXPECT_EQ(tiny.xs.size(), 2u);

    // Huge sample count → clamped to 4096 upper bound.
    auto huge = sampleFormulaCurve(g, "", 0.0f, 1.0f, 100000, binds);
    EXPECT_EQ(huge.xs.size(), 4096u);
}

TEST(FormulaNodeEditorSampler, UnboundVariableFallsBackToZero)
{
    // Skip the `bindings` map entirely — variables the evaluator needs
    // but aren't provided must default to 0 instead of throwing. Without
    // this guarantee the panel would flash errors on every template that
    // has coefficients the user hasn't populated yet. aerodynamic_drag has
    // three more variables besides the swept one, all factors of a product.
    NodeGraph g = graphForTemplate("aerodynamic_drag");
    ASSERT_GT(g.nodeCount(), 0u);

    auto sample = sampleFormulaCurve(g, "vDotN", 0.0f, 1.0f, 8, {});

    EXPECT_TRUE(sample.error.empty()) << sample.error;
    ASSERT_EQ(sample.ys.size(), 8u);
    EXPECT_FLOAT_EQ(sample.ys.back(), 0.0f);
}

// ---------------------------------------------------------------------------
// Panel state — loadTemplate / access
// ---------------------------------------------------------------------------

TEST(FormulaNodeEditorPanelState, LoadTemplatePopulatesGraphAndInputs)
{
    FormulaNodeEditorPanel panel;  // No initialize() — widget stays dormant.

    ASSERT_TRUE(panel.loadTemplate("ease_in_sine"));
    EXPECT_EQ(panel.loadedTemplate(), "ease_in_sine");
    EXPECT_GT(panel.graph().nodeCount(), 1u);
    EXPECT_FALSE(panel.inputs().empty());
    EXPECT_NE(findOutputNodeId(panel.graph()), 0u);

    // recomputePreview should have run during loadTemplate and left a
    // valid curve for the default sweep range.
    const auto& sample = panel.previewSample();
    EXPECT_TRUE(sample.error.empty()) << sample.error;
    EXPECT_FALSE(sample.xs.empty());
}

TEST(FormulaNodeEditorPanelState, LoadUnknownTemplateReturnsFalse)
{
    FormulaNodeEditorPanel panel;
    EXPECT_FALSE(panel.loadTemplate("definitely_not_a_template"));
    EXPECT_TRUE(panel.loadedTemplate().empty());
    EXPECT_EQ(panel.graph().nodeCount(), 0u);
}

TEST(FormulaNodeEditorPanelState, SweepRangeUpdatePropagatesToPreview)
{
    FormulaNodeEditorPanel panel;
    ASSERT_TRUE(panel.loadTemplate("ease_in_sine"));

    panel.setSweepRange(-2.0f, 3.0f);
    panel.recomputePreview();

    const auto& sample = panel.previewSample();
    ASSERT_FALSE(sample.xs.empty());
    EXPECT_FLOAT_EQ(sample.xs.front(), -2.0f);
    EXPECT_FLOAT_EQ(sample.xs.back(),   3.0f);
}

// ---------------------------------------------------------------------------
// The drawn panel
// ---------------------------------------------------------------------------

namespace
{

/// The drawn panel, open, in an ImGui context with no window.
class DrawnNodeEditor : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ImPlot::CreateContext();
        m_panel.initialize();
        m_panel.open();
        m_driver.frames(3);
    }
    void TearDown() override
    {
        m_panel.shutdown();
        ImPlot::DestroyContext();
    }

    /// The child window whose name has @a part in its last segment.
    static ImGuiWindow* findChild(const std::string& part)
    {
        for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        {
            const char* lastSegment = std::strrchr(window->Name, '/');
            if (lastSegment && std::string(lastSegment).find(part) != std::string::npos)
                return window;
        }
        return nullptr;
    }

    FormulaNodeEditorPanel m_panel;
    Vestige::Test::PanelDriver m_driver{[this] { m_panel.draw(); }, ImVec2(1100.0f, 700.0f)};
};

} // namespace

TEST_F(DrawnNodeEditor, DraggingATemplateOntoTheCanvasLoadsIt_1133)
{
    const std::string name = PhysicsTemplates::createAll().front().name;
    ImGuiWindow* catalog = findChild("##catalog");
    ImGuiWindow* canvas = findChild("##canvas_");
    ASSERT_NE(catalog, nullptr);
    ASSERT_NE(canvas, nullptr);
    const auto item = m_driver.find(catalog->GetID(name.c_str()));
    ASSERT_TRUE(item.has_value()) << name << " is not on show in the catalog";
    ASSERT_TRUE(m_panel.loadedTemplate().empty());

    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 centre(canvas->Pos.x + canvas->Size.x * 0.5f, canvas->Pos.y + canvas->Size.y * 0.5f);
    io.AddMouseButtonEvent(0, true);
    m_driver.frames();
    for (int step = 1; step <= 10; ++step)
    {
        const float t = static_cast<float>(step) / 10.0f;
        io.AddMousePosEvent(item->x + (centre.x - item->x) * t, item->y + (centre.y - item->y) * t);
        m_driver.frames();
    }
    m_driver.frames(2);
    io.AddMouseButtonEvent(0, false);
    m_driver.frames(2);

    EXPECT_EQ(m_panel.loadedTemplate(), name);
    EXPECT_GT(m_panel.graph().nodeCount(), 1u);
}

TEST_F(DrawnNodeEditor, ThePreviewIsRecomputedOnlyWhenSomethingChanged_1299)
{
    ASSERT_TRUE(m_panel.loadTemplate("ease_in_sine"));
    m_driver.frames(2);
    // A recompute makes the new samples while the old ones are still held, so
    // it always moves them.
    const float* samples = m_panel.previewSample().xs.data();
    m_driver.frames(5);
    EXPECT_EQ(m_panel.previewSample().xs.data(), samples);

    m_panel.setSweepRange(0.0f, 0.5f);
    m_driver.frames(2);
    ASSERT_FALSE(m_panel.previewSample().xs.empty());
    EXPECT_FLOAT_EQ(m_panel.previewSample().xs.back(), 0.5f);

    m_panel.graph() = NodeGraph{};
    m_driver.frames(2);
    EXPECT_FALSE(m_panel.previewSample().error.empty()) << "a changed graph kept its old curve";
}
