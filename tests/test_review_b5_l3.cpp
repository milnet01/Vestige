// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_review_b5_L3.cpp
/// @brief Review 2026-12-03, batch 5, lane L3: editor panel fixes
///        (asset browser, viewers, wizard, dialogs, 2D panels).

#include "gl_test_fixture.h"
#include "test_helpers.h"

#include "core/event_bus.h"
#include "editor/panels/asset_browser_panel.h"
#include "editor/panels/first_run_wizard.h"
#include "editor/panels/hdri_viewer_panel.h"
#include "editor/panels/import_dialog.h"
#include "editor/panels/script_editor_panel.h"
#include "editor/panels/terrain_panel.h"
#include "editor/panels/tilemap_panel.h"
#include "editor/panels/ui_runtime_panel.h"
#include "editor/panels/update_dialog.h"
#include "editor/selection.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "systems/ui_system.h"
#include "ui/ui_canvas.h"
#include "ui/ui_element.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <stb_image_write.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace Vestige::Test
{

namespace
{

/// A per-test folder under the temp directory, removed when the test ends.
struct ScopedDir
{
    fs::path path;
    explicit ScopedDir(const std::string& tag)
        : path(fs::temp_directory_path()
               / ("vestige_b5_l3_" + tag + "_" + Testing::vestigeTestStamp()))
    {
        fs::create_directories(path);
    }
    ~ScopedDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    ScopedDir(const ScopedDir&) = delete;
    ScopedDir& operator=(const ScopedDir&) = delete;
};

/// An ImGui context with a font, for tests that run one frame headless.
struct ScopedImGui
{
    ScopedImGui()
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(640.0f, 480.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
    }
    ~ScopedImGui() { ImGui::DestroyContext(); }
    ScopedImGui(const ScopedImGui&) = delete;
    ScopedImGui& operator=(const ScopedImGui&) = delete;
};

bool writePng(const fs::path& file)
{
    const std::array<std::uint8_t, 16> pixels = {
        255, 0, 0, 255,   0, 255, 0, 255,
        0, 0, 255, 255,   255, 255, 255, 255,
    };
    return stbi_write_png(file.string().c_str(), 2, 2, 4, pixels.data(), 8) != 0;
}

} // namespace

// --------------------------------------------------------------------------
// C-434: a HUD toggle writes only its own element.
// --------------------------------------------------------------------------

TEST(UIRuntimePanelReview, ToggleWritesOnlyItsOwnHudElement_C434)
{
    UISystem ui;
    ui.setRootScreen(GameScreen::Playing);
    ASSERT_EQ(ui.getCanvas().getElementCount(), 4u);
    ASSERT_FALSE(ui.getCanvas().getElementAt(1)->visible)
        << "precondition: the HUD prefab hides the FPS counter";

    UIRuntimePanel panel;   // toggles default to all true
    panel.applyHudToggle(ui, UIRuntimePanel::HudElement::Crosshair, false);

    EXPECT_FALSE(ui.getCanvas().getElementAt(0)->visible);
    EXPECT_FALSE(ui.getCanvas().getElementAt(1)->visible)
        << "turning off the crosshair made the FPS counter appear";

    panel.syncHudTogglesFrom(ui);
    EXPECT_FALSE(panel.isHudElementVisible(UIRuntimePanel::HudElement::FpsCounter))
        << "the checkbox must show the FPS counter as hidden";
}

// --------------------------------------------------------------------------
// C-432: the tilemap resize fields are bounded.
// --------------------------------------------------------------------------

TEST(TilemapPanelReview, LayerSizeIsClampedToTheEditorLimit_C432)
{
    EXPECT_EQ(TilemapPanel::clampLayerDimension(30000), TilemapPanel::MAX_LAYER_DIMENSION);
    EXPECT_EQ(TilemapPanel::clampLayerDimension(64), 64);
    EXPECT_EQ(TilemapPanel::clampLayerDimension(-3), 0);
}

// --------------------------------------------------------------------------
// C-424: hiding "More templates" drops a selection among them.
// --------------------------------------------------------------------------

TEST(FirstRunWizardReview, HidingMoreTemplatesDropsAHiddenSelection_C424)
{
    const std::vector<GameTemplateConfig> featured = featuredTemplates();
    const std::vector<GameTemplateConfig> more = moreTemplates();
    ASSERT_FALSE(featured.empty());
    ASSERT_FALSE(more.empty());

    FirstRunWizard wizard;
    wizard.initialize(nullptr);   // empty asset root: no availability filter
    wizard.setShowMore(true);
    wizard.selectTemplateIndex(static_cast<int>(featured.size()));
    ASSERT_TRUE(wizard.selectedTemplate().has_value());
    ASSERT_EQ(wizard.selectedTemplate()->displayName, more.front().displayName);

    wizard.setShowMore(false);
    ASSERT_TRUE(wizard.selectedTemplate().has_value());
    EXPECT_EQ(wizard.selectedTemplate()->displayName, featured.front().displayName)
        << "Create would build a template the user can no longer see";
}

// --------------------------------------------------------------------------
// C-224: saved node positions are kept per script.
// --------------------------------------------------------------------------

TEST(ScriptEditorReview, ScriptsSharingNodeIdsGetSeparateLayoutIds_C224)
{
    const ScopedDir dir("script_layout");
    const fs::path a = dir.path / "door.vscript";
    const fs::path b = dir.path / "chest.vscript";
    {
        ScriptEditorPanel writer;
        ASSERT_TRUE(writer.saveAs(a.string()));
        ASSERT_TRUE(writer.saveAs(b.string()));
    }

    ScriptEditorPanel panel;
    ASSERT_TRUE(panel.open(a.string()));
    const uintptr_t idInA = panel.editorNodeId(1);
    ASSERT_TRUE(panel.open(b.string()));
    const uintptr_t idInB = panel.editorNodeId(1);
    EXPECT_NE(idInA, idInB) << "node 1 of two scripts shares one saved position";

    ASSERT_TRUE(panel.open(a.string()));
    EXPECT_EQ(panel.editorNodeId(1), idInA) << "a script's layout id must be stable";
}

// --------------------------------------------------------------------------
// C-225: terrain Quick Save writes into the project folder.
// --------------------------------------------------------------------------

TEST(TerrainPanelReview, QuickSaveUsesTheProjectFolder_C225)
{
    const fs::path project = fs::path("project") / "assets";
    TerrainPanel panel;
    panel.setQuickSaveDirectory(project);
    EXPECT_EQ(panel.quickSavePath(TerrainPanel::kQuickHeightmapFile),
              project / TerrainPanel::kQuickHeightmapFile);
    EXPECT_EQ(panel.quickSavePath(TerrainPanel::kQuickSplatmapFile),
              project / TerrainPanel::kQuickSplatmapFile);
}

// --------------------------------------------------------------------------
// C-226: release notes at level 0 are not indented.
// --------------------------------------------------------------------------

TEST(UpdateDialogReview, TopLevelNotesLinesAreNotIndented_C226)
{
    const ScopedImGui imgui;
    ImGui::NewFrame();
    ImGui::Begin("notes");
    const float left = ImGui::GetCursorPosX();

    UpdateDialog::indentNotesLine(0);
    EXPECT_FLOAT_EQ(ImGui::GetCursorPosX(), left)
        << "a top-level line was indented past its own sub-bullets";
    UpdateDialog::unindentNotesLine(0);

    UpdateDialog::indentNotesLine(1);
    EXPECT_FLOAT_EQ(ImGui::GetCursorPosX(), left + UpdateDialog::kNotesIndentPx);
    UpdateDialog::unindentNotesLine(1);
    EXPECT_FLOAT_EQ(ImGui::GetCursorPosX(), left);

    ImGui::End();
    ImGui::Render();
}

// --------------------------------------------------------------------------
// GL-context tests.
// --------------------------------------------------------------------------

class PanelReviewGLTest : public GLTestFixture {};

// C-223: each OBJ import gets its own material.
TEST_F(PanelReviewGLTest, EachObjImportGetsItsOwnMaterial_C223)
{
    const ScopedDir dir("import_material");
    const fs::path obj = dir.path / "tri.obj";
    {
        std::ofstream out(obj);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n";
    }

    Scene scene("Imports");
    ResourceManager resources;
    Selection selection;
    ImportDialog dialog;

    dialog.importFile(scene, resources, selection, obj, glm::vec3(0.0f));
    Entity* first = scene.findEntityById(selection.getPrimaryId());
    dialog.importFile(scene, resources, selection, obj, glm::vec3(0.0f));
    Entity* second = scene.findEntityById(selection.getPrimaryId());
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    ASSERT_NE(first, second);

    const auto* firstMesh = first->getComponent<MeshRenderer>();
    const auto* secondMesh = second->getComponent<MeshRenderer>();
    ASSERT_NE(firstMesh, nullptr);
    ASSERT_NE(secondMesh, nullptr);
    EXPECT_NE(firstMesh->getMaterial(), secondMesh->getMaterial())
        << "two imports of one file share a material, so recolouring one recolours both";
}

// C-219: the browser holds its thumbnail textures, so the texture cache
// cannot evict (and delete) one the grid still draws.
TEST_F(PanelReviewGLTest, ThumbnailTextureSurvivesCacheEviction_C219)
{
    const ScopedDir browsed("thumb_browsed");
    const ScopedDir other("thumb_other");
    ASSERT_TRUE(writePng(browsed.path / "a.png"));
    ASSERT_TRUE(writePng(other.path / "b.png"));

    const ScopedImGui imgui;
    ResourceManager resources;
    resources.setTextureCacheLimit(1);
    AssetBrowserPanel panel;
    panel.initialize(browsed.path.string(), resources);

    ImGui::NewFrame();
    ImGui::Begin("assets");
    panel.draw();   // loads one thumbnail per frame: a.png
    ImGui::End();
    ImGui::Render();
    ASSERT_EQ(resources.getTextureCount(), 1u) << "the thumbnail did not load";

    // Loading another texture past the limit evicts what nobody holds.
    {
        const auto b = resources.loadTexture((other.path / "b.png").string(), false);
        ASSERT_NE(b, nullptr);
    }
    EXPECT_EQ(resources.getTextureCount(), 2u)
        << "the browser's thumbnail was evicted while the grid still shows it";
}

// C-425: a failed "Set as Scene Environment" is reported in the panel.
TEST_F(PanelReviewGLTest, FailedEnvironmentLoadIsReported_C425)
{
    EventBus bus;
    Renderer renderer(bus);   // not initialised: it has no skybox to load into
    HdriViewerPanel panel;
    panel.openHdri("missing_" + Testing::vestigeTestStamp() + ".hdr", nullptr);

    EXPECT_FALSE(panel.setAsSceneEnvironment(renderer));
    EXPECT_FALSE(panel.environmentStatus().empty())
        << "the panel gave no feedback when the environment load failed";
}

// C-643: closing the HDRI viewer frees the HDRI's GPU resources.
TEST_F(PanelReviewGLTest, ClosingTheHdriViewerReleasesTheHdri_C643)
{
    const ScopedDir dir("hdri_close");
    const fs::path hdr = dir.path / "sky.hdr";
    std::vector<float> pixels(16 * 8 * 3, 0.5f);
    ASSERT_NE(stbi_write_hdr(hdr.string().c_str(), 16, 8, 3, pixels.data()), 0);

    ResourceManager resources;
    HdriViewerPanel panel;
    panel.openHdri(hdr.string(), &resources);
    ASSERT_TRUE(panel.hasHdriResources()) << "the HDRI did not load";

    panel.setOpen(false);
    panel.draw(nullptr);   // closed: returns before any ImGui call
    EXPECT_FALSE(panel.hasHdriResources())
        << "the closed viewer still holds the HDRI in video memory";
}

} // namespace Vestige::Test
