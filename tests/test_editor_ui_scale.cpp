// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_ui_scale.cpp
/// @brief 3D_E-1814: the UI scale setting enlarges the editor's text and
///        spacing, "no choice made" follows the screen, and 1 is exactly the
///        original look.
#include "dialog_driver.h"
#include "test_helpers.h"

#include "core/accessibility_wire_strings.h"
#include "core/settings.h"
#include "core/settings_apply.h"
#include "editor/dialog_layout.h"
#include "editor/ui_scale.h"
#include "editor/widgets/node_editor_widget.h"

#include <gtest/gtest.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>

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

// === The node canvas ===

TEST(NodeCanvasScale, ALayoutScalesItsPlacesAndNothingElse_1814)
{
    const std::string saved =
        R"({"nodes":{"node:7":{"location":{"x":10.5,"y":-4}}},"selection":null,)"
        R"("view":{"scroll":{"x":3,"y":5},"visible_rect":{"max":{"x":8,"y":6},"min":{"x":1,"y":2}},"zoom":0.5}})";
    EXPECT_EQ(scaleNodeLayout(saved, 1.0f), saved);

    const nlohmann::json twice = nlohmann::json::parse(scaleNodeLayout(saved, 2.0f));
    EXPECT_EQ(twice["nodes"]["node:7"]["location"]["x"], 21.0);
    EXPECT_EQ(twice["nodes"]["node:7"]["location"]["y"], -8.0);
    EXPECT_EQ(twice["view"]["scroll"]["y"], 10.0);
    EXPECT_EQ(twice["view"]["visible_rect"]["max"]["x"], 16.0);
    EXPECT_EQ(twice["view"]["zoom"], 0.5);
    EXPECT_EQ(nlohmann::json::parse(scaleNodeLayout(twice.dump(), 0.5f)),
              nlohmann::json::parse(scaleNodeLayout(saved, 1.0f)));

    EXPECT_EQ(scaleNodeLayout("not json", 2.0f), "not json");
    EXPECT_EQ(scaleNodeLayout("", 2.0f), "");
}

TEST(NodeCanvasScale, NodesKeepTheirPlacesInTheFileAtEveryScale_1814)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path()
        / ("vestige_canvas_" + Testing::vestigeTestStamp() + ".json");
    NodeEditorWidget widget;
    bool placeNodes = true;
    ImVec2 second(300.0f, 60.0f);
    DialogDriver driver(1.0f, [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(800.0f, 600.0f));
        ImGui::Begin("Graph");
        if (widget.beginCanvas("canvas"))
        {
            if (placeNodes)
            {
                widget.setNodePosition(1, 0.0f, 0.0f);
                widget.setNodePosition(2, second.x, second.y);
                placeNodes = false;
            }
            for (uintptr_t id : {uintptr_t{1}, uintptr_t{2}})
            {
                widget.beginNode(id);
                ImGui::TextUnformatted("Node");
                widget.endNode();
            }
            widget.endCanvas();
        }
        ImGui::End();
    });
    widget.initialize(path.string());
    driver.frames(3);

    const auto savedPlace = [&path]()
    {
        std::ifstream in(path);
        const nlohmann::json file = nlohmann::json::parse(in, nullptr, false);
        const nlohmann::json place = file.is_object()
            ? file["nodes"]["node:2"]["location"] : nlohmann::json();
        return place.is_object()
            ? ImVec2(place["x"].get<float>(), place["y"].get<float>()) : ImVec2(-1.0f, -1.0f);
    };
    EXPECT_FLOAT_EQ(savedPlace().x, 300.0f);

    ImGui::GetStyle().FontScaleMain = 2.0f;
    driver.frames(3);
    std::error_code ec;
    fs::remove(path, ec);
    placeNodes = true;  // written at 2, meant at 1
    second = ImVec2(310.0f, 70.0f);
    driver.frames(3);
    EXPECT_FLOAT_EQ(savedPlace().x, 310.0f);
    EXPECT_FLOAT_EQ(savedPlace().y, 70.0f);

    widget.shutdown();
    fs::remove(path, ec);
}
