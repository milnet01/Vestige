// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_load_notice.cpp
/// @brief 3D_E-1089: a preset or prefab that loads with replaced values says so.
#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"
#include "test_helpers.h"

#include "editor/load_notice.h"
#include "editor/panels/inspector_panel.h"
#include "editor/selection.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

using namespace Vestige;
namespace fs = std::filesystem;

TEST(LoadNotice, SaysHowManyValuesAndWhereToLook)
{
    EXPECT_EQ(loadNotice("Prefab 'lamp'", 0), "");
    EXPECT_EQ(loadNotice("Prefab 'lamp'", 1),
              "Prefab 'lamp' loaded, but 1 value could not be used.\n"
              "The Console names it and what was used instead.");
    EXPECT_EQ(loadNotice("Prefab 'lamp'", 3),
              "Prefab 'lamp' loaded, but 3 values could not be used.\n"
              "The Console names them and what was used instead.");
}

// The preview in the material section draws with GL.
class LoadNoticeGl : public Vestige::Test::GLTestFixture {};

TEST_F(LoadNoticeGl, TheInspectorTellsOfAPresetWithReplacedValues)
{
    const Testing::ScopedTempDir dir("load_notice");
    const fs::path preset = dir.path() / "materials" / "brass.json";
    fs::create_directories(preset.parent_path());
    std::ofstream(preset) << R"({"type":"PBR","albedo":[0.9,0.9,0.9],"metallic":"x"})";
    ResourceManager resources;
    Scene scene("Notices");
    Entity* entity = scene.createEntity("Host");
    const auto material = std::make_shared<Material>();
    entity->addComponent<MeshRenderer>()->setMaterial(material);
    Selection selection;
    selection.select(entity->getId());
    InspectorPanel panel;
    panel.setResourceManager(&resources);
    panel.initialize(dir.path().string());
    Vestige::Test::PanelDriver driver{[&]()
                             {
                                 ImGui::Begin("inspector");
                                 panel.draw(&scene, selection);
                                 ImGui::End();
                             },
                             ImVec2(400.0f, 1400.0f)};
    driver.frames(2);
    const ImGuiID section = Vestige::Test::PanelDriver::idIn("inspector", "Material");
    const ImGuiID load = ImHashStr("Load", 0, section);
    ASSERT_TRUE(driver.pickNextByKeyboard(ImHashStr("##MatLoadPreset", 0, section)));
    EXPECT_EQ(panel.takeNotice(), "");

    ASSERT_TRUE(driver.click(load));

    EXPECT_EQ(material->getAlbedo(), glm::vec3(0.9f));
    EXPECT_EQ(panel.takeNotice(), loadNotice("Material preset 'brass'", 1));
    EXPECT_EQ(panel.takeNotice(), "") << "told once";

    std::ofstream(preset) << "[]";
    ASSERT_TRUE(driver.click(load));
    EXPECT_NE(panel.takeNotice().find("Could not load"), std::string::npos);
}
