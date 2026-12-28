// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_ui_scale.cpp
/// @brief 3D_E-1814: the UI scale setting enlarges the editor's text and
///        spacing, "no choice made" follows the screen, and 1 is exactly the
///        original look.
#include "dialog_driver.h"
#include "gl_test_fixture.h"
#include "test_helpers.h"

#include "core/accessibility_wire_strings.h"
#include "core/settings.h"
#include "core/settings_apply.h"
#include "core/settings_editor.h"
#include "editor/dialog_layout.h"
#include "editor/editor.h"
#include "editor/ui_scale.h"
#include "editor/widgets/node_editor_widget.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>
#include <imfilebrowser.h>
#include <imgui_impl_glfw.h>
#include <imgui_internal.h>
#include <imgui_node_editor.h>
#include <nlohmann/json.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace Vestige;
using Vestige::Test::DialogDriver;

TEST(EditorUiScale, NoChoiceTakesTheScreensScale_1814)
{
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, 1.75f), 1.75f);
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, 9.0f), MAX_SCREEN_UI_SCALE);
    // Never smaller than normal; a virtual screen can report 0.
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, 0.75f), 1.0f);
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, 0.0f), 1.0f);
    EXPECT_FLOAT_EQ(editorUiScale(UI_SCALE_AUTO, std::numeric_limits<float>::quiet_NaN()), 1.0f);
}

TEST(EditorUiScale, AChosenScaleWinsOverTheScreens_1814)
{
    EXPECT_FLOAT_EQ(editorUiScale("1.0x", 2.0f), 1.0f);
    EXPECT_FLOAT_EQ(editorUiScale("1.25x", 2.0f), 1.25f);
    EXPECT_FLOAT_EQ(editorUiScale("1.5x", 1.0f), 1.5f);
    EXPECT_FLOAT_EQ(editorUiScale("2.0x", 1.0f), 2.0f);
}

TEST(EditorUiScale, ScalesFromTheUnscaledStyleAndReturnsToItExactly_1814)
{
    float textHeight = 0.0f;
    DialogDriver driver(1.0f, [&textHeight]() { textHeight = ImGui::GetTextLineHeight(); });
    driver.frames(2);
    const ImGuiStyle normal = ImGui::GetStyle();
    const ImGuizmo::Style normalGizmo = ImGuizmo::GetStyle();
    EditorUiScale scale;
    scale.captureStyle();

    scale.apply(2.0f);
    EXPECT_FLOAT_EQ(scale.current(), 2.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().ScrollbarSize, normal.ScrollbarSize * 2.0f);
    EXPECT_FLOAT_EQ(ImGui::GetStyle().FramePadding.x, normal.FramePadding.x * 2.0f);
    EXPECT_FLOAT_EQ(ImGuizmo::GetStyle().TranslationLineArrowSize,
                    normalGizmo.TranslationLineArrowSize * 2.0f);
    driver.frames(1);
    EXPECT_FLOAT_EQ(textHeight, 36.0f);

    scale.apply(1.5f);  // from 1, not from 2
    EXPECT_FLOAT_EQ(ImGui::GetStyle().ScrollbarSize, normal.ScrollbarSize * 1.5f);
    driver.frames(1);

    scale.apply(1.0f);
    driver.frames(1);
    EXPECT_EQ(std::memcmp(&ImGui::GetStyle(), &normal, sizeof(ImGuiStyle)), 0);
    EXPECT_EQ(std::memcmp(&ImGuizmo::GetStyle(), &normalGizmo, sizeof(normalGizmo)), 0);
}

namespace
{

void drawFloatingWindow()
{
    ImGui::SetNextWindowPos(ImVec2(700.0f, 50.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(601.0f, 401.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Floating");
    ImGui::End();
}

}  // namespace

TEST(EditorUiScale, AFloatingWindowGrowsWithItsTextAndComesBack_1814)
{
    DialogDriver driver(1.0f, drawFloatingWindow);
    driver.frames(3);
    EditorUiScale scale;
    scale.captureStyle();
    const ImGuiWindow* window = ImGui::FindWindowByName("Floating");
    ASSERT_NE(window, nullptr);

    scale.apply(1.5f);
    driver.frames(2);
    EXPECT_FLOAT_EQ(window->SizeFull.x, 901.0f);
    EXPECT_FLOAT_EQ(window->SizeFull.y, 601.0f);

    // At 3 it would not fit the 1600 x 1000 screen.
    scale.apply(3.0f);
    driver.frames(2);
    EXPECT_FLOAT_EQ(window->SizeFull.x, 1520.0f);
    EXPECT_FLOAT_EQ(window->SizeFull.y, 950.0f);
    EXPECT_LE(window->Pos.x + window->SizeFull.x, 1600.0f);
    EXPECT_LE(window->Pos.y + window->SizeFull.y, 1000.0f);

    scale.apply(1.0f);
    driver.frames(2);
    EXPECT_FLOAT_EQ(window->SizeFull.x, 601.0f);
    EXPECT_FLOAT_EQ(window->SizeFull.y, 401.0f);
    EXPECT_FLOAT_EQ(window->Pos.x, 700.0f);
    EXPECT_FLOAT_EQ(window->Pos.y, 50.0f);
}

// === Panels ===

namespace
{

/// What one frame of a panel looked like.
struct PanelLook
{
    float lineHeight = 0.0f;
    float textHeight = 0.0f;
    float fieldWidth = 0.0f;
    float sidewaysScroll = 0.0f;
    ImVec2 size;
};

PanelLook lookAtPanel(float textScale)
{
    PanelLook look;
    DialogDriver driver(textScale, [&look]()
    {
        beginPanel("Panel", nullptr, ImVec2(300.0f, 200.0f));
        look.lineHeight = ImGui::GetTextLineHeight();
        look.fieldWidth = ImGui::CalcItemWidth();
        ImGui::TextUnformatted("A line of text that is far too long for a panel as narrow as this one");
        look.textHeight = ImGui::GetItemRectSize().y;
        ImGui::Dummy(ImVec2(900.0f, 10.0f));
        look.sidewaysScroll = ImGui::GetScrollMaxX();
        look.size = ImGui::GetWindowSize();
        ImGui::End();
    });
    driver.frames(4);
    return look;
}

}  // namespace

TEST(EditorPanel, EnlargedItKeepsItsTextAndLabelsInSight_1814)
{
    const PanelLook look = lookAtPanel(2.0f);
    EXPECT_FLOAT_EQ(look.size.x, 600.0f);
    EXPECT_FLOAT_EQ(look.size.y, 400.0f);
    // The wide item makes the panel scroll sideways; the text still wraps at
    // the edge that is seen, not at the end of that item.
    EXPECT_GT(look.sidewaysScroll, 0.0f);
    EXPECT_GE(look.textHeight, look.lineHeight * 2.0f);
    EXPECT_LE(look.fieldWidth, look.size.x - 340.0f);
}

TEST(EditorPanel, AtNormalTextItIsAnOrdinaryWindow_1814)
{
    const PanelLook look = lookAtPanel(1.0f);
    EXPECT_FLOAT_EQ(look.textHeight, look.lineHeight);
    EXPECT_FLOAT_EQ(look.sidewaysScroll, 0.0f);
}

TEST(EditorPanel, AColourFieldTooNarrowForItsNumbersShowsOnlyTheColour_1814)
{
    const auto flagsAt = [](float textScale, float width)
    {
        ImGuiColorEditFlags flags = ImGuiColorEditFlags_None;
        DialogDriver driver(textScale, [&flags, width]()
        {
            ImGui::Begin("Colours");
            ImGui::PushItemWidth(width);
            flags = colourFieldFlags(4);
            ImGui::PopItemWidth();
            ImGui::End();
        });
        driver.frames(2);
        return flags;
    };
    EXPECT_EQ(flagsAt(2.0f, 100.0f), ImGuiColorEditFlags_NoInputs);
    EXPECT_EQ(flagsAt(2.0f, 600.0f), ImGuiColorEditFlags_None);
    EXPECT_EQ(flagsAt(1.0f, 50.0f), ImGuiColorEditFlags_None);
}

// === The setting ===

TEST(SettingsUiScale, NoChoiceAndAChosenNormalSizeAreSavedApart_1814)
{
    Settings settings;
    EXPECT_EQ(settings.accessibility.uiScalePreset, UI_SCALE_AUTO);
    Settings back;
    ASSERT_TRUE(back.fromJson(settings.toJson()));
    EXPECT_EQ(back.accessibility.uiScalePreset, UI_SCALE_AUTO);

    settings.accessibility.uiScalePreset = "1.0x";
    ASSERT_TRUE(back.fromJson(settings.toJson()));
    EXPECT_EQ(back.accessibility.uiScalePreset, "1.0x");
}

TEST(SettingsUiScale, AnOldFileKeepsAChosenScaleAndItsDefaultIsNoChoice_1814)
{
    nlohmann::json old = Settings{}.toJson();
    old["schemaVersion"] = 7;

    old["accessibility"]["uiScalePreset"] = "1.0x";
    Settings back;
    ASSERT_TRUE(back.fromJson(old));
    EXPECT_EQ(back.accessibility.uiScalePreset, UI_SCALE_AUTO);
    EXPECT_EQ(back.schemaVersion, kCurrentSchemaVersion);

    old["accessibility"]["uiScalePreset"] = "1.5x";
    ASSERT_TRUE(back.fromJson(old));
    EXPECT_EQ(back.accessibility.uiScalePreset, "1.5x");

    old.erase("accessibility");
    Settings without;
    ASSERT_TRUE(without.fromJson(old));
    EXPECT_EQ(without.accessibility.uiScalePreset, UI_SCALE_AUTO);
}

TEST(SettingsUiScale, WithNoChoiceTheGamesMenusStayAtTheirNormalSize_1814)
{
    struct Sink final : UIAccessibilityApplySink
    {
        UIScalePreset scale = UIScalePreset::X2_0;
        void applyScaleContrastMotion(UIScalePreset s, bool, bool) override { scale = s; }
    } sink;
    applyUIAccessibility(AccessibilitySettings{}, sink);
    EXPECT_EQ(sink.scale, UIScalePreset::X1_0);
}

// === The editor itself ===

class EditorUiScaleGlTest : public Vestige::Test::GLTestFixture
{
};

TEST_F(EditorUiScaleGlTest, TheEditorDrawsAtTheChosenScaleAtOnce_1814)
{
    Editor editor;
    const std::string assets = std::filesystem::path(VESTIGE_FONT_DIR).parent_path().string();
    ASSERT_TRUE(editor.initialize(glfwGetCurrentContext(), assets));
    ImGui::GetIO().IniFilename = nullptr;
    SettingsEditor settings(Settings{}, SettingsEditor::ApplyTargets{});
    editor.wireSettingsEditorPanel(&settings, nullptr, {});
    const auto textScaleAt = [&](const char* preset)
    {
        settings.mutate([preset](Settings& s) { s.accessibility.uiScalePreset = preset; });
        editor.prepareFrame();
        editor.drawPanels(nullptr, nullptr, nullptr, nullptr, nullptr);
        editor.endFrame();
        return ImGui::GetStyle().FontScaleMain;
    };
    EXPECT_FLOAT_EQ(textScaleAt("2.0x"), 2.0f);
    EXPECT_FLOAT_EQ(textScaleAt("1.25x"), 1.25f);
    EXPECT_FLOAT_EQ(textScaleAt("1.0x"), 1.0f);
    EXPECT_FLOAT_EQ(textScaleAt(UI_SCALE_AUTO),
                    editorUiScale(UI_SCALE_AUTO,
                                  ImGui_ImplGlfw_GetContentScaleForWindow(glfwGetCurrentContext())));
}

// === Window sizes in the layout file ===

namespace
{

/// One run of a program with one floating window and a layout file.
class LayoutSession
{
public:
    LayoutSession(const std::string& layoutFile, float textScale)
        : m_driver(1.0f, [this]() { draw(); })
    {
        m_scale.captureStyle();
        m_scale.saveWithLayout();
        m_scale.apply(textScale);  // the editor sets it before it reads the file
        ImGui::LoadIniSettingsFromMemory(layoutFile.c_str(), layoutFile.size());
    }

    void setScale(float textScale) { m_scale.apply(textScale); m_driver.frames(2); }

    void open(ImGuiWindowFlags flags = 0)
    {
        m_isOpen = true;
        m_flags = flags;
        m_driver.frames(2);
    }

    void resize(float width, float height)
    {
        ImGui::SetWindowSize("Floating", ImVec2(width, height));
        m_driver.frames(2);
    }

    /// Left, top, width and height of the window.
    ImVec4 place() const
    {
        const ImGuiWindow* window = ImGui::FindWindowByName("Floating");
        return window ? ImVec4(window->Pos.x, window->Pos.y, window->SizeFull.x, window->SizeFull.y)
                      : ImVec4();
    }

    std::string layoutFile() const { return ImGui::SaveIniSettingsToMemory(); }

private:
    void draw()
    {
        if (m_isOpen)
        {
            ImGui::Begin("Floating", nullptr, m_flags);
            ImGui::End();
        }
    }

    bool m_isOpen = false;
    ImGuiWindowFlags m_flags = 0;
    DialogDriver m_driver;
    EditorUiScale m_scale;
};

void expectPlace(const ImVec4& place, float x, float y, float width, float height)
{
    EXPECT_FLOAT_EQ(place.x, x);
    EXPECT_FLOAT_EQ(place.y, y);
    EXPECT_FLOAT_EQ(place.z, width);
    EXPECT_FLOAT_EQ(place.w, height);
}

/// What a version without UI scales, or one at scale 1, has saved.
const char* const NORMAL_LAYOUT = "[Window][Floating]\nPos=700,50\nSize=601,401\nCollapsed=0\n\n";

}  // namespace

TEST(EditorUiScaleLayout, AWindowSavedAtNormalSizeOpensEnlargedAndComesBack_1814)
{
    LayoutSession session(NORMAL_LAYOUT, 1.5f);
    session.open();
    expectPlace(session.place(), 698.0f, 50.0f, 901.0f, 601.0f);
    session.setScale(1.0f);
    expectPlace(session.place(), 700.0f, 50.0f, 601.0f, 401.0f);
}

TEST(EditorUiScaleLayout, AWindowNotYetOpenedChangesWithTheScale_1814)
{
    LayoutSession session(NORMAL_LAYOUT, 1.0f);
    session.setScale(1.5f);
    session.open();
    EXPECT_FLOAT_EQ(session.place().z, 901.0f);
    session.setScale(1.0f);
    expectPlace(session.place(), 700.0f, 50.0f, 601.0f, 401.0f);
}

// The Room, Roof, Stair, Path and Cutout tools size themselves.
TEST(EditorUiScaleLayout, ASelfSizingToolComesBackToItsPlace_1814)
{
    LayoutSession session(NORMAL_LAYOUT, 1.0f);
    session.setScale(3.0f);  // moved before it was opened
    session.open(ImGuiWindowFlags_AlwaysAutoResize);
    EXPECT_FLOAT_EQ(session.place().x, 80.0f);
    EXPECT_FLOAT_EQ(session.place().y, 84.0f);
    const float ownWidth = session.place().z;
    EXPECT_LT(ownWidth, 1000.0f);
    session.setScale(1.0f);
    EXPECT_FLOAT_EQ(session.place().x, 700.0f);
    EXPECT_FLOAT_EQ(session.place().y, 50.0f);
}

TEST(EditorUiScaleLayout, AWindowResizedWhileEnlargedComesBackToItsPlace_1814)
{
    LayoutSession session(NORMAL_LAYOUT, 3.0f);
    session.open();
    expectPlace(session.place(), 80.0f, 84.0f, 1520.0f, 870.0f);
    session.resize(900.0f, 600.0f);
    session.setScale(1.0f);
    expectPlace(session.place(), 700.0f, 50.0f, 300.0f, 200.0f);
}

TEST(EditorUiScaleLayout, AWindowKeepsItsNormalPlaceThroughARestart_1814)
{
    std::string atThree;
    {
        LayoutSession session(NORMAL_LAYOUT, 3.0f);
        session.open();
        // Held within the screen below the menu bar, so the file's size and place say too little.
        expectPlace(session.place(), 80.0f, 84.0f, 1520.0f, 870.0f);
        atThree = session.layoutFile();
    }
    {
        LayoutSession session(atThree, 3.0f);
        session.open();
        expectPlace(session.place(), 80.0f, 84.0f, 1520.0f, 870.0f);
        session.setScale(1.0f);
        expectPlace(session.place(), 700.0f, 50.0f, 601.0f, 401.0f);
    }
    LayoutSession session(atThree, 1.0f);
    session.open();
    expectPlace(session.place(), 700.0f, 50.0f, 601.0f, 401.0f);
    EXPECT_EQ(session.layoutFile().find("EditorUiScale"), std::string::npos)
        << "at scale 1 the file is ImGui's own";
}

TEST(EditorUiScaleLayout, AFileBrowserGrowsWhenItWasOpenBefore_1814)
{
    ImGui::FileBrowser browser;
    DialogDriver driver(1.0f, [&browser]()
    {
        fitFileBrowser(browser);
        browser.Display();
    });
    EditorUiScale scale;
    scale.captureStyle();
    const auto sizeWhenOpened = [&]()
    {
        browser.Open();
        driver.frames(3);
        ImVec2 size;
        for (const ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
        {
            if ((window->Flags & ImGuiWindowFlags_Modal) != 0)
            {
                size = window->SizeFull;
            }
        }
        browser.Close();
        driver.frames(2);
        return size;
    };
    EXPECT_FLOAT_EQ(sizeWhenOpened().x, 700.0f);
    scale.apply(2.0f);
    const ImVec2 enlarged = sizeWhenOpened();
    EXPECT_FLOAT_EQ(enlarged.x, 1400.0f);
    EXPECT_FLOAT_EQ(enlarged.y, 900.0f);
    scale.apply(1.0f);
    EXPECT_FLOAT_EQ(sizeWhenOpened().x, 700.0f);
}

// === The node canvas ===

namespace
{

/// A node canvas in a window, its layout file, and a graph that is shown.
class CanvasSession
{
public:
    explicit CanvasSession(const std::string& layout)
        : m_path(std::filesystem::temp_directory_path()
                 / ("vestige_canvas_" + Testing::vestigeTestStamp() + ".json"))
        , m_driver(1.0f, [this]() { draw(); })
    {
        std::ofstream(m_path, std::ios::binary) << layout;
        m_widget.initialize(m_path.string());
    }

    ~CanvasSession()
    {
        m_widget.shutdown();
        std::error_code ec;
        std::filesystem::remove(m_path, ec);
    }

    CanvasSession(const CanvasSession&) = delete;
    CanvasSession& operator=(const CanvasSession&) = delete;

    void show(const std::vector<uintptr_t>& nodes) { m_nodes = nodes; m_driver.frames(3); }

    void setScale(float textScale)
    {
        ImGui::GetStyle().FontScaleMain = textScale;
        m_driver.frames(3);
    }

    void setWindowSize(ImVec2 size) { m_windowSize = size; }

    void place(uintptr_t id, float x, float y)
    {
        m_toPlace = [this, id, x, y]() { m_widget.setNodePosition(id, x, y); };
        m_driver.frames(3);
    }

    /// Where a node was drawn, on the canvas.
    ImVec2 drawnAt(uintptr_t id) { return m_drawnAt[id]; }

    nlohmann::json saved() const
    {
        std::ifstream in(m_path);
        return nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
    }

    /// The saved x and y of a node.
    std::pair<double, double> savedPlace(uintptr_t id) const
    {
        const nlohmann::json::json_pointer at("/nodes/node:" + std::to_string(id) + "/location");
        const nlohmann::json file = saved();
        return file.contains(at)
            ? std::make_pair(file[at]["x"].get<double>(), file[at]["y"].get<double>())
            : std::make_pair(-1.0, -1.0);
    }

private:
    void draw()
    {
        ImGui::SetNextWindowSize(m_windowSize);
        ImGui::Begin("Graph", nullptr, ImGuiWindowFlags_NoScrollbar);
        if (m_widget.beginCanvas("canvas"))
        {
            if (m_toPlace)
            {
                std::exchange(m_toPlace, nullptr)();
            }
            for (const uintptr_t id : m_nodes)
            {
                m_widget.beginNode(id);
                const ImVec4 padding = ax::NodeEditor::GetStyle().NodePadding;
                const ImVec2 at = ImGui::GetCursorScreenPos();
                m_drawnAt[id] = ImVec2(at.x - padding.x, at.y - padding.y);
                ImGui::TextUnformatted("Node");
                m_widget.endNode();
            }
            m_widget.endCanvas();
        }
        ImGui::End();
    }

    std::filesystem::path m_path;
    std::vector<uintptr_t> m_nodes;
    std::function<void()> m_toPlace;
    std::map<uintptr_t, ImVec2> m_drawnAt;
    ImVec2 m_windowSize = ImVec2(800.0f, 600.0f);
    DialogDriver m_driver;
    NodeEditorWidget m_widget;
};

/// Nodes 1 and 2 are one script's, 11 and 12 another's.
const char* const TWO_SCRIPTS =
    R"({"nodes":{"node:1":{"location":{"x":0,"y":0}},"node:2":{"location":{"x":301,"y":-47}},)"
    R"("node:11":{"location":{"x":13,"y":7}},"node:12":{"location":{"x":407,"y":99}}},"selection":null,)"
    R"("view":{"scroll":{"x":-200,"y":-200},"visible_rect":{"max":{"x":600,"y":400},"min":{"x":-200,"y":-200}},"zoom":1}})";

void expectSavedPlaces(const CanvasSession& session, const char* when)
{
    EXPECT_EQ(session.savedPlace(2), std::make_pair(301.0, -47.0)) << when;
    EXPECT_EQ(session.savedPlace(11), std::make_pair(13.0, 7.0)) << when;
    EXPECT_EQ(session.savedPlace(12), std::make_pair(407.0, 99.0)) << when;
}

double viewMiddleX(const nlohmann::json& layout)
{
    const nlohmann::json& rect = layout["view"]["visible_rect"];
    return (rect["min"]["x"].get<double>() + rect["max"]["x"].get<double>()) * 0.5;
}

}  // namespace

TEST(NodeCanvasScale, NodesKeepTheirPlacesThroughEveryChangeOfScale_1814)
{
    CanvasSession session(TWO_SCRIPTS);
    session.show({1, 2});  // the other script is not opened
    expectSavedPlaces(session, "before");
    session.setScale(2.0f);
    EXPECT_FLOAT_EQ(session.drawnAt(2).x, 602.0f);
    expectSavedPlaces(session, "at 2");
    session.setScale(1.0f);
    EXPECT_FLOAT_EQ(session.drawnAt(2).x, 301.0f);
    expectSavedPlaces(session, "back from 2");
    session.setScale(1.25f);
    EXPECT_FLOAT_EQ(session.drawnAt(2).x, 376.0f);
    expectSavedPlaces(session, "at 1.25");
    session.setScale(1.5f);
    session.setScale(1.0f);
    EXPECT_FLOAT_EQ(session.drawnAt(2).x, 301.0f);
    EXPECT_FLOAT_EQ(session.drawnAt(2).y, -47.0f);
    expectSavedPlaces(session, "back from 1.5");

    session.show({11, 12});
    EXPECT_FLOAT_EQ(session.drawnAt(12).x, 407.0f);
    EXPECT_FLOAT_EQ(session.drawnAt(12).y, 99.0f);
    expectSavedPlaces(session, "with the other script open");
}

TEST(NodeCanvasScale, ANodePlacedOnAnEnlargedCanvasIsMeantAtNormalSize_1814)
{
    CanvasSession session("");
    session.setScale(1.25f);
    session.place(2, 301.0f, 70.5f);  // a half pixel goes down, as at scale 1
    session.show({2});
    EXPECT_FLOAT_EQ(session.drawnAt(2).x, 376.0f);
    EXPECT_EQ(session.savedPlace(2), std::make_pair(301.0, 70.0));
}

TEST(NodeCanvasScale, TheTextOfAnOpenGraphGrowsOnTheScreen_1814)
{
    CanvasSession session(TWO_SCRIPTS);
    session.show({1, 2});
    const nlohmann::json before = session.saved();
    const double zoom = before["view"]["zoom"].get<double>();

    session.setScale(2.0f);  // in a window that stays as it is, as when docked
    const nlohmann::json docked = session.saved();
    EXPECT_NEAR(docked["view"]["zoom"].get<double>(), zoom, 1e-3);
    EXPECT_NEAR(viewMiddleX(docked), viewMiddleX(before) * 2.0, 1.0);

    session.setScale(1.0f);
    EXPECT_NEAR(session.saved()["view"]["zoom"].get<double>(), zoom, 1e-3);
    EXPECT_NEAR(viewMiddleX(session.saved()), viewMiddleX(before), 1.0);

    session.setWindowSize(ImVec2(1500.0f, 900.0f));  // in one that grows with the text
    session.setScale(2.0f);
    EXPECT_NEAR(session.saved()["view"]["zoom"].get<double>(), zoom, 1e-3);
}
