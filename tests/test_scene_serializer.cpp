// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_serializer.cpp
/// @brief Unit tests for scene save/load round-trip serialization.
#include "editor/scene_serializer.h"
#include "core/event_bus.h"
#include "core/logger.h"
#include "core/system_events.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/light_component.h"
#include "scene/rigid_body_2d_component.h"
#include "renderer/material.h"
#include "renderer/renderer.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include "test_helpers.h"

using namespace Vestige;
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Test fixture — no GPU context needed (serialization is pure data)
// ---------------------------------------------------------------------------

class SceneSerializerTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Unique per-process: ctest -j runs each TEST_F as a separate
        // process; a shared path let one process's TearDown remove_all
        // another process's in-flight files.
        m_testDir = fs::temp_directory_path()
                  / ("vestige_test_scenes_" + Testing::vestigeTestStamp());
        fs::create_directories(m_testDir);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_testDir, ec);
    }

    fs::path m_testDir;
};

// ---------------------------------------------------------------------------
// Scene metadata
// ---------------------------------------------------------------------------

TEST_F(SceneSerializerTest, ReadMetadataFromEmptyFile)
{
    const fs::path path = m_testDir / "empty.scene";
    std::ofstream(path).close();
    ASSERT_EQ(fs::file_size(path), 0u);

    SceneMetadata meta = SceneSerializer::readMetadata(path);
    EXPECT_EQ(meta.formatVersion, 0);
    EXPECT_TRUE(meta.name.empty());
}

TEST_F(SceneSerializerTest, ReadMetadataFromValidFile)
{
    // Write a minimal valid scene file
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = 1;
    j["vestige_scene"]["name"] = "Test Scene";
    j["vestige_scene"]["engine_version"] = "0.5.0";
    j["vestige_scene"]["created"] = "2026-03-20T00:00:00Z";
    j["entities"] = nlohmann::json::array();

    fs::path path = m_testDir / "meta_test.scene";
    std::ofstream out(path);
    out << j.dump(4);
    out.close();

    SceneMetadata meta = SceneSerializer::readMetadata(path);
    EXPECT_EQ(meta.formatVersion, 1);
    EXPECT_EQ(meta.name, "Test Scene");
    EXPECT_EQ(meta.engineVersion, "0.5.0");
    EXPECT_EQ(meta.created, "2026-03-20T00:00:00Z");
}

// 3D_E-0683: the stamp written into every saved scene is the project version
// of the build that wrote it, read from the top-level CMakeLists.txt, which
// the release recipe bumps. It read a hard-coded "0.5.0" the project had never
// been at.
TEST(SceneSerializerEngineVersion, MatchesTheCMakeProjectVersion)
{
    std::ifstream in(VESTIGE_ROOT_CMAKELISTS);
    ASSERT_TRUE(in.is_open()) << VESTIGE_ROOT_CMAKELISTS;
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    std::smatch m;
    ASSERT_TRUE(std::regex_search(
        text, m, std::regex(R"(project\s*\(\s*Vestige\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+))")));
    // A build given -DVESTIGE_VERSION_STAMP stamps that instead.
    const std::string expectedStamp = std::string(VESTIGE_TEST_STAMP_OVERRIDE).empty()
        ? m[1].str()
        : std::string(VESTIGE_TEST_STAMP_OVERRIDE);
    EXPECT_EQ(std::string(SceneSerializer::ENGINE_VERSION), expectedStamp);

    // The root VERSION file is the release workflows' floor and must name the
    // same version; it had drifted to 0.1.60 while CMake said 0.1.70.
    std::ifstream versionFile(fs::path(VESTIGE_ROOT_CMAKELISTS).parent_path() / "VERSION");
    ASSERT_TRUE(versionFile.is_open());
    std::string version;
    std::getline(versionFile, version);
    EXPECT_EQ(version, m[1].str()) << "VERSION and CMakeLists.txt project(VERSION) disagree";
}

// ---------------------------------------------------------------------------
// File structure validation
// ---------------------------------------------------------------------------

TEST_F(SceneSerializerTest, ReadMetadataReturnsZeroVersionForMissingHeader)
{
    // Write a JSON file without the vestige_scene header
    nlohmann::json j;
    j["entities"] = nlohmann::json::array();

    fs::path path = m_testDir / "no_header.scene";
    std::ofstream out(path);
    out << j.dump(4);
    out.close();

    SceneMetadata meta = SceneSerializer::readMetadata(path);
    EXPECT_EQ(meta.formatVersion, 0);  // Missing header → version 0
}

TEST_F(SceneSerializerTest, ReadMetadataEchoesRawFormatVersion)
{
    // readMetadata() is a thin parser; it does not gate on format version.
    // loadScene rejects a future format (RejectedLoadPublishesNothing_INV7).
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = 999;
    j["vestige_scene"]["name"] = "Future";
    j["entities"] = nlohmann::json::array();

    fs::path path = m_testDir / "future_version.scene";
    std::ofstream out(path);
    out << j.dump(4);
    out.close();

    SceneMetadata meta = SceneSerializer::readMetadata(path);
    EXPECT_EQ(meta.formatVersion, 999);
}

// 3D_E-0730 INV-7: a file loadScene rejects announces nothing and leaves the
// scene as it was, so the replacement opens only after validation.
TEST_F(SceneSerializerTest, RejectedLoadPublishesNothing_INV7)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = 999;
    j["vestige_scene"]["name"] = "Future";
    j["entities"] = nlohmann::json::array();

    fs::path path = m_testDir / "future_version_load.scene";
    std::ofstream out(path);
    out << j.dump(4);
    out.close();

    Scene scene("Kept");
    const uint32_t keptId = scene.createEntity("KeepMe")->getId();
    EventBus bus;
    scene.attachEventBus(&bus);
    int events = 0;
    bus.subscribe<SceneUnloadedEvent>([&events](const SceneUnloadedEvent&) { ++events; });
    bus.subscribe<SceneLoadedEvent>([&events](const SceneLoadedEvent&) { ++events; });

    ResourceManager resources;
    SceneSerializerResult result = SceneSerializer::loadScene(scene, path, resources);

    EXPECT_FALSE(result.success);
    EXPECT_EQ(events, 0);
    EXPECT_NE(scene.findEntityById(keptId), nullptr);
    EXPECT_EQ(scene.getName(), "Kept");
}

// 3D_E-0854: a scene file with no environment or terrain block describes a
// scene without them, so loading it must not keep the previous scene's. A
// v1 file (no such blocks) must still load.
class SceneSerializerResetGlTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_dir = fs::temp_directory_path()
              / ("vestige_test_reset_" + Testing::vestigeTestStamp());
        fs::create_directories(m_dir);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    fs::path writeBareScene(int formatVersion)
    {
        nlohmann::json j;
        j["vestige_scene"]["format_version"] = formatVersion;
        j["vestige_scene"]["name"] = "Bare";
        j["entities"] = nlohmann::json::array();
        const fs::path path = m_dir / "bare.scene";
        std::ofstream out(path);
        out << j.dump(4);
        return path;
    }

    fs::path m_dir;
};

static size_t treeCount(const FoliageManager& foliage)
{
    std::vector<AABB> trunks;
    foliage.appendTreeTrunkColliders(trunks, 0.3f, 6.0f);
    return trunks.size();
}

TEST_F(SceneSerializerResetGlTest, BlocklessSceneClearsPreviousTerrainAndFoliage_0854)
{
    ResourceManager resources;
    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(1.0f, 0.0f, 1.0f);
    foliage.placeTree(tree, 0.0f);
    ASSERT_EQ(treeCount(foliage), 1u);
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));

    for (int version : {1, SceneSerializer::CURRENT_FORMAT_VERSION})
    {
        Scene scene("Previous");
        SceneSerializerResult result = SceneSerializer::loadScene(
            scene, writeBareScene(version), resources, &foliage, &terrain, nullptr);

        ASSERT_TRUE(result.success) << "version " << version << ": " << result.errorMessage;
        EXPECT_EQ(treeCount(foliage), 0u) << "version " << version;
        EXPECT_FALSE(terrain.isInitialized()) << "version " << version;

        // Put the previous scene's data back for the next round.
        foliage.placeTree(tree, 0.0f);
        ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    }
}

// A file that cannot be read is refused, and the open scene stays as it was.
static void expectLoadRefused(const fs::path& path)
{
    EXPECT_EQ(SceneSerializer::readMetadata(path).formatVersion, 0);

    Scene scene("Kept");
    const uint32_t keptId = scene.createEntity("KeepMe")->getId();
    ResourceManager resources;
    const SceneSerializerResult result = SceneSerializer::loadScene(scene, path, resources);

    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.errorMessage.empty());
    EXPECT_NE(scene.findEntityById(keptId), nullptr);
    EXPECT_EQ(scene.getName(), "Kept");
}

TEST_F(SceneSerializerTest, LoadRejectsNonexistentFile)
{
    expectLoadRefused(m_testDir / "does_not_exist.scene");
}

TEST_F(SceneSerializerTest, LoadRejectsInvalidJson)
{
    fs::path path = m_testDir / "invalid.scene";
    std::ofstream out(path);
    out << "not valid json {{{";
    out.close();

    expectLoadRefused(path);
}

// ---------------------------------------------------------------------------
// Scene::Replacement empties the scene
// ---------------------------------------------------------------------------

// 3D_E-1138: a scene whose terrain settings are invalid loads without
// terrain; the previous scene's terrain does not stay.
TEST_F(SceneSerializerResetGlTest, InvalidTerrainSettingsDropThePreviousTerrain_1138)
{
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));

    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = "BadTerrain";
    j["entities"] = nlohmann::json::array();
    j["terrain"]["width"] = 1;  // below the 3-sample minimum
    const fs::path path = m_dir / "bad_terrain.scene";
    {
        std::ofstream out(path);
        out << j.dump(4);
    }

    Scene scene("Previous");
    SceneSerializerResult result = SceneSerializer::loadScene(
        scene, path, resources, nullptr, &terrain, nullptr);
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_GE(result.warningCount, 1);
    EXPECT_FALSE(terrain.isInitialized());
}

// 3D_E-1443: a damaged side file can hold NaN or infinity. Each bad value is
// replaced (flat height, grass), the rest stay, and the load says so.
TEST_F(SceneSerializerResetGlTest, NonFiniteTerrainValuesAreReplacedAndReported_1443)
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float ENDLESS = std::numeric_limits<float>::infinity();
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    std::vector<float> heights(terrain.getHeights().size(), 0.5f);
    heights[0] = NOT_A_NUMBER;
    heights[1] = ENDLESS;
    heights[2] = -ENDLESS;
    const glm::vec4 rock(0.0f, 1.0f, 0.0f, 0.0f);
    const glm::vec4 grass(1.0f, 0.0f, 0.0f, 0.0f);
    std::vector<glm::vec4> splats(terrain.getSplats().size(), rock);
    splats[0].y = NOT_A_NUMBER;
    splats[1].w = ENDLESS;

    const fs::path path = m_dir / "damaged.scene";
    Scene scene("Damaged");
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, &terrain).success);
    for (const auto& entry : fs::directory_iterator(m_dir))
    {
        if (entry.path().extension() == ".r32")
        {
            ASSERT_TRUE(Terrain::writeHeightmapFile(entry.path(), heights));
        }
        else if (entry.path().extension() == ".splat")
        {
            ASSERT_TRUE(Terrain::writeSplatmapFile(entry.path(), splats));
        }
    }

    const SceneSerializerResult result =
        SceneSerializer::loadScene(scene, path, resources, nullptr, &terrain);

    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 2);  // one for each file
    ASSERT_EQ(terrain.getHeights().size(), heights.size());
    for (const std::size_t i : {0u, 1u, 2u})
    {
        EXPECT_EQ(terrain.getHeights()[i], 0.0f) << i;
    }
    EXPECT_EQ(terrain.getHeights()[3], 0.5f);
    ASSERT_EQ(terrain.getSplats().size(), splats.size());
    EXPECT_EQ(terrain.getSplats()[0], grass);
    EXPECT_EQ(terrain.getSplats()[1], grass);
    EXPECT_EQ(terrain.getSplats()[2], rock);
}

// 3D_E-1473: on Windows the side files' names went into the scene in the
// system's 8-bit code page, so a scene named in another alphabet lost its
// terrain on the next load, and the save after that deleted the files.
TEST_F(SceneSerializerResetGlTest, SceneNamedInAnyAlphabetKeepsItsTerrain_1473)
{
    const char* const names[] = {
        "Caf\xC3\xA9",                       // Café
        "\xD7\x9E\xD7\xA9\xD7\x9B\xD7\x9F",  // mishkan, the Tabernacle, in Hebrew
    };
    for (const char* name : names)
    {
        SCOPED_TRACE(name);
        const fs::path folder = m_dir / fs::u8path(name);
        fs::create_directories(folder);
        const fs::path path = folder / fs::u8path(std::string(name) + ".scene");
        ResourceManager resources;
        Terrain terrain;
        ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
        const std::vector<float> hill(terrain.getHeights().size(), 0.5f);
        const fs::path raw = m_dir / "hill.r32";
        ASSERT_TRUE(Terrain::writeHeightmapFile(raw, hill));
        ASSERT_TRUE(terrain.loadHeightmap(raw));

        Scene scene(name);
        for (int round = 0; round < 2; ++round)  // the second save cleans up after the first
        {
            SceneSerializerResult result;
            ASSERT_NO_THROW(result = SceneSerializer::saveScene(scene, path, resources, nullptr,
                                                                &terrain));
            ASSERT_TRUE(result.success) << result.errorMessage;
            terrain.shutdown();
            ASSERT_NO_THROW(result = SceneSerializer::loadScene(scene, path, resources, nullptr,
                                                                &terrain));
            ASSERT_TRUE(result.success) << result.errorMessage;
            EXPECT_EQ(result.warningCount, 0);
            ASSERT_TRUE(terrain.isInitialized());
            EXPECT_EQ(terrain.getHeights(), hill);
        }
        EXPECT_EQ(std::distance(fs::directory_iterator(folder), fs::directory_iterator{}), 3)
            << "one scene, one heightmap, one splatmap";
    }
}

TEST_F(SceneSerializerTest, ClearEntitiesRemovesAllChildren)
{
    Scene scene("Test");
    scene.createEntity("A");
    scene.createEntity("B");
    scene.createEntity("C");

    EXPECT_EQ(scene.getRoot()->getChildren().size(), 3u);

    { Scene::Replacement replacement(scene); }
    EXPECT_EQ(scene.getRoot()->getChildren().size(), 0u);
}

TEST_F(SceneSerializerTest, SetNameWorks)
{
    Scene scene("Original");
    EXPECT_EQ(scene.getName(), "Original");

    scene.setName("Renamed");
    EXPECT_EQ(scene.getName(), "Renamed");
}

// Note: the engine's atomic-write path (write to .tmp + rename) is
// exercised in tests/test_atomic_write_routing.cpp against the real
// SceneSerializer save path. Tests that wrote via std::ofstream and
// asserted fs::exists() proved nothing about the production code path
// and have been removed.

// ---------------------------------------------------------------------------
// JSON structure of serialized entity data
// ---------------------------------------------------------------------------

// /test-audit 2026-05-17 Ts19-A3: the previous shape-reference tests asserted
// on a JSON value they had just constructed by hand (tautology — passes
// regardless of what the production serializer emits). These replacements
// drive `EntitySerializer::serializeEntity` directly and assert the same
// shape against the *production* output, so a field rename in the serializer
// without a matching update here will now fail.
TEST_F(SceneSerializerTest, EntityJsonShapeMatchesProductionSerializer)
{
    Scene scene("ShapeTest");
    Entity* e = scene.createEntity("TestEntity");
    e->transform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    e->transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);
    e->transform.scale    = glm::vec3(1.0f, 1.0f, 1.0f);
    e->setVisible(true);
    e->setLocked(false);

    ResourceManager resources;
    nlohmann::json entityJson = EntitySerializer::serializeEntity(*e, resources);

    EXPECT_EQ(entityJson["name"], "TestEntity");
    ASSERT_TRUE(entityJson.contains("transform"));
    EXPECT_FLOAT_EQ(entityJson["transform"]["position"][0].get<float>(), 1.0f);
    EXPECT_FLOAT_EQ(entityJson["transform"]["position"][1].get<float>(), 2.0f);
    EXPECT_FLOAT_EQ(entityJson["transform"]["position"][2].get<float>(), 3.0f);
    EXPECT_FLOAT_EQ(entityJson["transform"]["rotation"][1].get<float>(), 90.0f);
    EXPECT_TRUE(entityJson["visible"].get<bool>());
    EXPECT_FALSE(entityJson["locked"].get<bool>());
}

TEST_F(SceneSerializerTest, SceneEnvelopeRoundTripsThroughSerializer)
{
    Scene sceneOut("MyScene");
    Entity* cube = sceneOut.createEntity("Cube");
    cube->transform.position = glm::vec3(0.0f);

    ResourceManager resources;
    fs::path scenePath = m_testDir / "envelope_roundtrip.scene";
    auto saveResult = SceneSerializer::saveScene(sceneOut, scenePath.string(), resources);
    ASSERT_TRUE(saveResult.success) << saveResult.errorMessage;

    // Read the raw JSON back and check the production envelope shape.
    std::ifstream f(scenePath);
    ASSERT_TRUE(f.good());
    nlohmann::json sceneJson;
    f >> sceneJson;

    ASSERT_TRUE(sceneJson.contains("vestige_scene"));
    ASSERT_TRUE(sceneJson.contains("entities"));
    EXPECT_EQ(sceneJson["vestige_scene"]["format_version"],
              SceneSerializer::CURRENT_FORMAT_VERSION);
    EXPECT_EQ(sceneJson["entities"].size(), 1u);
    EXPECT_EQ(sceneJson["entities"][0]["name"], "Cube");
}

// 3D_E-0967 INV-7 / 3D_E-1063 / 3D_E-1838: scenes save as format 5 (built meshes
// save as recipes, fog and the colour look are blocks), and a version-2 scene
// still loads.
TEST_F(SceneSerializerTest, SavedSceneIsVersion5)
{
    Scene scene("V3");
    ResourceManager resources;
    const fs::path path = m_testDir / "v3.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);
    EXPECT_EQ(SceneSerializer::readMetadata(path).formatVersion, 5);
}

TEST_F(SceneSerializerTest, Version2SceneStillLoads)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = 2;
    j["vestige_scene"]["name"] = "Old";
    j["entities"] = nlohmann::json::array();
    const fs::path path = m_testDir / "v2.scene";
    {
        std::ofstream out(path);
        out << j.dump(4);
    }
    Scene scene;
    ResourceManager resources;
    const SceneSerializerResult result = SceneSerializer::loadScene(scene, path, resources);
    EXPECT_TRUE(result.success) << result.errorMessage;
}

// 3D_E-1096: a scene file whose fields hold the wrong type fails the load or
// falls back; it never throws out of the editor.
static fs::path writeJson(const fs::path& path, const nlohmann::json& j)
{
    std::ofstream out(path);
    out << j.dump(4);
    return path;
}

TEST_F(SceneSerializerTest, WrongTypedFormatVersionFailsTheLoad_1096)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = "3";
    j["entities"] = nlohmann::json::array();
    const fs::path path = writeJson(m_testDir / "string_version.scene", j);

    Scene scene("Kept");
    ResourceManager resources;
    SceneSerializerResult result;
    EXPECT_NO_THROW(result = SceneSerializer::loadScene(scene, path, resources));
    EXPECT_FALSE(result.success);
    EXPECT_EQ(scene.getName(), "Kept");
}

TEST_F(SceneSerializerTest, WrongTypedNameAndMusicFallBack_1096)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = 42;
    j["entities"] = nlohmann::json::array();
    j["music"]["loopAll"] = "yes";
    j["music"]["layers"] = nlohmann::json::array({{{"layer", 7}, {"clip", false}}});
    const fs::path path = writeJson(m_testDir / "typed.scene", j);

    Scene scene;
    ResourceManager resources;
    MusicSceneSettings music;
    SceneSerializerResult result;
    EXPECT_NO_THROW(result = SceneSerializer::loadScene(
        scene, path, resources, nullptr, nullptr, &music));
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(scene.getName(), "typed");
    EXPECT_TRUE(music.loopAll);
    EXPECT_TRUE(music.layers.empty());
}

/// Whether a warning in the log holds every one of @a parts.
static bool warningNames(const std::vector<std::string>& parts)
{
    const auto entries = Logger::getEntries();
    return std::any_of(entries.begin(), entries.end(), [&parts](const LogEntry& entry)
    {
        return entry.level == LogLevel::Warning
            && std::all_of(parts.begin(), parts.end(), [&entry](const std::string& part)
               { return entry.message.find(part) != std::string::npos; });
    });
}

// 2D bodies ignored their scale, masks and switches up to 0.1.78, and tilemaps
// drew behind all sprites. The maker of a scene from then hears what to check.
TEST_F(SceneSerializerTest, AnOlder2DSceneNamesWhatToCheckInOneWarning)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["entities"] = nlohmann::json::array();
    const auto add = [&j](const char* name, const glm::vec3& scale, nlohmann::json components)
    {
        j["entities"].push_back({{"name", name},
                                 {"transform", {{"scale", {scale.x, scale.y, scale.z}}}},
                                 {"components", std::move(components)}});
    };
    const nlohmann::json none = nlohmann::json::object();
    add("Plain", glm::vec3(1.0f), {{"RigidBody2D", none}, {"Collider2D", none}});
    add("TurnedRound", glm::vec3(-1.0f, 1.0f, 1.0f), {{"RigidBody2D", none}, {"Collider2D", none}});
    add("Stretched", glm::vec3(4.0f, 1.0f, 1.0f), {{"RigidBody2D", none}, {"Collider2D", none}});
    add("Masked", glm::vec3(1.0f), {{"RigidBody2D", {{"maskBits", 2}}}, {"Collider2D", none}});
    add("Walker", glm::vec3(1.0f),
        {{"RigidBody2D", none}, {"Collider2D", none}, {"CharacterController2D", none}});
    add("Tiles", glm::vec3(3.0f), {{"Tilemap", none}});
    add("Backdrop", glm::vec3(3.0f), {{"Sprite", {{"sortingLayer", -10}}}});
    add("InFront", glm::vec3(3.0f), {{"Sprite", none}});

    for (const char* version : {"0.1.77", "0.1.78", "", "0.1.79", "0.2.0"})
    {
        SCOPED_TRACE(version);
        j["vestige_scene"]["engine_version"] = version;
        const fs::path path = writeJson(m_testDir / "level.scene", j);
        Logger::clearEntries();
        Scene scene;
        ResourceManager resources;
        ASSERT_TRUE(SceneSerializer::loadScene(scene, path, resources).success);
        ASSERT_EQ(scene.findEntity("Masked")->getComponent<RigidBody2DComponent>()->maskBits, 2u);

        const bool isOlder = std::string(version) < "0.1.79";
        EXPECT_EQ(warningNames({"'Stretched' (scale)", "'Masked' (collision mask)",
                                "'Walker' (falls", "'Backdrop' (behind"}), isOlder);
        for (const char* unchanged : {"Plain", "TurnedRound", "Tiles", "InFront"})
        {
            EXPECT_FALSE(warningNames({unchanged})) << unchanged;
        }
    }
}

// 3D_E-1089: one wrongly typed field costs that field alone.
TEST_F(SceneSerializerTest, WrongTypedFieldKeepsTheRestAndIsNamed_1089)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["entities"] = nlohmann::json::parse(R"([
        {"name": "Lamp",
         "transform": {"position": [1, 2, 3], "scale": ["big", 1, 1]},
         "components": {"PointLight": {"constant": "x", "linear": 0.5, "diffuse": [0.1, 0.2, 0.3]}},
         "children": [{"name": "Shade"}]},
        {"name": "Bench"}])");
    const fs::path path = writeJson(m_testDir / "lamp.scene", j);
    Logger::clearEntries();

    Scene scene;
    ResourceManager resources;
    SceneSerializerResult result;
    ASSERT_NO_THROW(result = SceneSerializer::loadScene(scene, path, resources));

    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.entityCount, 3);
    EXPECT_EQ(result.warningCount, 2);
    EXPECT_NE(scene.findEntity("Bench"), nullptr);
    EXPECT_NE(scene.findEntity("Shade"), nullptr) << "a bad field cost the entity its children";
    const Entity* lamp = scene.findEntity("Lamp");
    ASSERT_NE(lamp, nullptr);
    EXPECT_EQ(lamp->transform.position, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(lamp->transform.scale, glm::vec3(1.0f));
    const auto* light = lamp->getComponent<PointLightComponent>();
    ASSERT_NE(light, nullptr);
    EXPECT_FLOAT_EQ(light->light.constant, 1.0f);
    EXPECT_FLOAT_EQ(light->light.linear, 0.5f);
    EXPECT_EQ(light->light.diffuse, glm::vec3(0.1f, 0.2f, 0.3f));
    EXPECT_TRUE(warningNames({"Lamp", "PointLight", "\"constant\""}));
    EXPECT_TRUE(warningNames({"Lamp", "\"scale\""}));
}

// Every field a component saves, given a value no field takes.
TEST_F(SceneSerializerTest, EveryComponentFieldOfTheWrongTypeIsNamed_1089)
{
    EntitySerializer::ensureBuiltinsRegistered();
    ResourceManager resources;
    int fieldsTried = 0;
    for (const auto& entry : ComponentSerializerRegistry::instance().entries())
    {
        if (entry.typeName.rfind("Test", 0) == 0)
        {
            continue;  // registered by another test
        }
        Scene defaults;
        Entity* made = defaults.createEntity("Made");
        entry.deserialize(nlohmann::json::object(), *made, resources);
        const nlohmann::json saved = entry.trySerialize(*made, resources);
        if (saved.is_null())
        {
            continue;  // MeshRenderer: none is made without a mesh
        }
        Logger::clearEntries();
        Scene unchanged;
        EntitySerializer::deserializeEntity(
            {{"name", "Untouched"}, {"components", {{entry.typeName, saved}}}}, unchanged, resources);
        EXPECT_FALSE(warningNames({"Load:"})) << entry.typeName << " warns about its own defaults";
        for (const auto& field : saved.items())
        {
            nlohmann::json entity = {{"name", "Edited"}};
            entity["components"][entry.typeName] = saved;
            entity["components"][entry.typeName][field.key()] = {{"wrong", true}};
            Logger::clearEntries();
            Scene scene;
            const Entity* loaded = nullptr;
            ASSERT_NO_THROW(loaded = EntitySerializer::deserializeEntity(entity, scene, resources))
                << entry.typeName << "." << field.key();
            ASSERT_NE(loaded, nullptr);
            EXPECT_TRUE(warningNames({"Edited", entry.typeName, "\"" + field.key() + "\""}))
                << entry.typeName << "." << field.key();
            ++fieldsTried;
        }
    }
    EXPECT_GT(fieldsTried, 100);
}

// A value of the right type that the engine still cannot take is named too:
// one out of range, a name of nothing, a list entry of the wrong kind.
TEST_F(SceneSerializerTest, EveryReplacedValueIsNamedAndCounted_1089)
{
    struct Case
    {
        const char* component;
        const char* saved;
        const char* named;  // in the one warning it gives
    };
    const Case cases[] = {
        {"RigidBody", R"({"mass": 2e6})", "\"mass\""},
        {"RigidBody", R"({"motionType": 9})", "\"motionType\""},
        {"RigidBody", R"({"surfaceMaterial": -1})", "\"surfaceMaterial\""},
        {"RigidBody", R"({"shapeSize": [-1, 1, 1]})", "\"shapeSize\""},
        {"Joint", R"({"limitMin": 30, "limitMax": 10})", "\"limitMin\""},
        {"AnimationStateMachine", R"({"transitions": [{"from": 0, "to": 4}]})", "\"transitions\""},
        {"SkeletonAnimator", R"({"model": "../x.glb"})", "../x.glb"},
        {"Tween", R"({"ease": "Bouncy"})", "Bouncy"},
        {"FacialAnimation", R"({"intensity": 7})", "\"intensity\""},
        {"LipSync", R"({"trackPath": "../x.json"})", "../x.json"},
        {"MeshRenderer", R"({"mesh": "gone.obj", "surfaceMaterial": 99})", "\"surfaceMaterial\""},
        {"MeshRenderer", R"({"mesh": "../x.obj"})", "../x.obj"},
        {"MeshRenderer", R"({"procedural": {"generator": "castle"}})", "\"procedural\""},
        {"MeshRenderer", R"({"material": {"metallic": 3}})", "\"metallic\""},
        {"MeshRenderer", R"({"material": {"type": "GLASS"}})", "GLASS"},
        {"MeshRenderer", R"({"material": {"alphaMode": "GLOW"}})", "GLOW"},
        {"MeshRenderer", R"({"material": {"textureFilters": "sharp"}})", "\"textureFilters\""},
        {"ParticleEmitter", R"({"maxParticles": 0})", "\"maxParticles\""},
        {"ParticleEmitter", R"({"shape": "star"})", "star"},
        {"ParticleEmitter", R"({"blendMode": "multiply"})", "multiply"},
        {"ParticleEmitter", R"({"shapeRadius": -2})", "\"shapeRadius\""},
        {"ParticleEmitter", R"({"startSizeMin": 90, "startSizeMax": 1})", "\"startSizeMin\""},
        {"WaterSurface", R"({"gridResolution": 100000})", "\"gridResolution\""},
        {"WaterSurface", R"({"reflectionMode": "mirror"})", "mirror"},
        {"WaterSurface", R"({"waves": [{}, {}, {}, {}, {}]})", "\"waves\""},
        {"AudioSource", R"({"bus": "Kazoo"})", "Kazoo"},
        {"AudioSource", R"({"priority": "Urgent"})", "Urgent"},
        {"AudioSource", R"({"occlusionMaterial": "Cheese"})", "Cheese"},
        {"AudioSource", R"({"attenuationModel": "Magic"})", "Magic"},
        {"AudioSource", R"({"clipPath": "../x.wav"})", "../x.wav"},
        {"ReverbZone", R"({"preset": "Moon"})", "Moon"},
        {"Camera", R"({"fov": 500})", "\"fov\""},
        {"Camera", R"({"projection": 5})", "\"projection\""},
        {"Sprite", R"({"animation": {"clips": [5]}})", "\"clips\""},
        {"Sprite", R"({"animation": {"current": "run"}})", "\"current\""},
        {"Sprite", R"({"pivot": [0, 1e9]})", "\"pivot\""},
        {"Tilemap", R"({"layers": [5]})", "\"layers\""},
        {"Tilemap", R"({"tiles": ["grass"]})", "\"tiles\""},
        {"Tilemap", R"({"layers": [{"name": "Floor", "width": 2, "height": 1, "cells": [1, "x"]}]})",
         "Floor"},
        {"Tilemap", R"({"layers": [{"name": "Floor", "width": 2, "height": 2, "cells": [1, 1]}]})",
         "Floor"},
        {"Collider2D", R"({"halfExtents": [-1, 1]})", "\"halfExtents\""},
        {"Camera2D", R"({"worldBounds": [5, 5, 1, 1]})", "\"worldBounds\""},
        {"ShmupController2D", R"({"areaMin": [0, 0], "areaMax": [-5, 5]})", "\"areaMax\""},
        {"Hovercraft", "{}", "Hovercraft"},
    };
    for (const Case& c : cases)
    {
        nlohmann::json j;
        j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
        nlohmann::json entity = {{"name", "Edited"}};
        entity["components"][c.component] = nlohmann::json::parse(c.saved);
        j["entities"] = nlohmann::json::array({entity});
        const fs::path path = writeJson(m_testDir / "values.scene", j);
        Logger::clearEntries();
        Scene scene;
        ResourceManager resources;

        const SceneSerializerResult result = SceneSerializer::loadScene(scene, path, resources);

        EXPECT_TRUE(result.success) << c.component << c.saved << ": " << result.errorMessage;
        EXPECT_EQ(result.warningCount, 1) << c.component << c.saved;
        EXPECT_TRUE(warningNames({"Edited", c.component, c.named})) << c.component << c.saved;
    }
}

// Windows cannot open these names, but a scene from Linux may hold them.
TEST_F(SceneSerializerTest, NamesWindowsReservesAreKeptThroughLoadAndSave)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    nlohmann::json entity = {{"name", "Named"}};
    entity["components"]["AudioSource"]["clipPath"] = "sounds/aux.wav";
    entity["components"]["LipSync"]["trackPath"] = "con/words.json";
    j["entities"] = nlohmann::json::array({entity});
    const fs::path path = writeJson(m_testDir / "names.scene", j);
    Scene scene;
    ResourceManager resources;
    const SceneSerializerResult loaded = SceneSerializer::loadScene(scene, path, resources);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_EQ(loaded.warningCount, 0);

    const fs::path again = m_testDir / "again.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, again, resources).success);
    const std::string saved = nlohmann::json::parse(std::ifstream(again)).dump();
    EXPECT_NE(saved.find("sounds/aux.wav"), std::string::npos) << saved;
    EXPECT_NE(saved.find("con/words.json"), std::string::npos) << saved;
}

TEST_F(SceneSerializerTest, ReadMetadataWithWrongTypesFallsBack_1096)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = 4.5;
    j["vestige_scene"]["created"] = 20261207;
    j["vestige_scene"]["author"] = nlohmann::json::array();
    j["entities"] = nlohmann::json::array();
    const fs::path path = writeJson(m_testDir / "meta.scene", j);

    SceneMetadata meta;
    EXPECT_NO_THROW(meta = SceneSerializer::readMetadata(path));
    EXPECT_EQ(meta.formatVersion, 0);
    EXPECT_TRUE(meta.created.empty());
    EXPECT_TRUE(meta.author.empty());
}

// 3D_E-1078: a scene name that is not valid UTF-8 (a Windows file name in
// the ANSI code page) saves instead of throwing.
TEST_F(SceneSerializerTest, NameThatIsNotUtf8StillSaves_1078)
{
    Scene scene(std::string("Caf\xE9"));
    ResourceManager resources;
    const fs::path path = m_testDir / "cafe.scene";
    SceneSerializerResult result;
    EXPECT_NO_THROW(result = SceneSerializer::saveScene(scene, path, resources));
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_TRUE(fs::exists(path));
}

// 3D_E-1033: the side-file names come from the scene file; only a bare file
// name inside the scene's folder is read.
TEST(SceneSerializerSideFile, TerrainSideFileStaysInTheSceneFolder)
{
    const fs::path dir = fs::path("scenes") / "a";
    EXPECT_EQ(SceneSerializer::terrainSideFile(dir, "", "s.heightmap.r32"),
              dir / "s.heightmap.r32");
    EXPECT_EQ(SceneSerializer::terrainSideFile(dir, "s.heightmap.12.r32", "x"),
              dir / "s.heightmap.12.r32");
    EXPECT_TRUE(SceneSerializer::terrainSideFile(dir, "../secret.r32", "x").empty());
    EXPECT_TRUE(SceneSerializer::terrainSideFile(dir, "/etc/passwd", "x").empty());
    EXPECT_TRUE(SceneSerializer::terrainSideFile(dir, "sub/x.r32", "x").empty());
    EXPECT_TRUE(SceneSerializer::terrainSideFile(dir, "..", "x").empty());
    EXPECT_TRUE(SceneSerializer::terrainSideFile(dir, ".", "x").empty());
}

// 3D_E-1063 (D-20, C-025): the fog is part of the scene file. Save, load into a
// fresh settings value, and every knob (and the placed volumes) comes back.
TEST_F(SceneSerializerTest, FogSettingsRoundTripThroughTheSceneFile)
{
    FogSceneSettings fog;
    fog.mode = FogMode::ExponentialSquared;
    fog.distance.colour = glm::vec3(0.1f, 0.2f, 0.3f);
    fog.distance.start = 12.0f;
    fog.distance.end = 345.0f;
    fog.distance.density = 0.031f;
    fog.heightEnabled = true;
    fog.height.fogHeight = 7.5f;
    fog.height.groundDensity = 0.07f;
    fog.height.heightFalloff = 0.9f;
    fog.height.maxOpacity = 0.8f;
    fog.sunEnabled = true;
    fog.sun.colour = glm::vec3(0.9f, 0.6f, 0.2f);
    fog.sun.exponent = 9.0f;
    fog.sun.startDistance = 21.0f;
    fog.volumetric.extinction = 0.02f;
    fog.volumetric.anisotropy = 0.45f;
    fog.volumetric.noise.enabled = true;
    fog.volumetric.noise.octaves = 4;
    fog.godRays.intensity = 1.7f;
    FogVolume mist;
    mist.shape = FogVolumeShape::Sphere;
    mist.center = glm::vec3(1.0f, 2.0f, 3.0f);
    mist.halfExtents = glm::vec3(4.0f, 0.0f, 0.0f);
    mist.density = 0.9f;
    mist.animSpeed = 0.25f;
    fog.volumes.push_back(mist);

    Scene scene("Fog");
    ResourceManager resources;
    const fs::path path = m_testDir / "fog.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, nullptr,
                                           nullptr, &fog).success);

    Scene loaded;
    FogSceneSettings back;
    const SceneSerializerResult result = SceneSerializer::loadScene(
        loaded, path, resources, nullptr, nullptr, nullptr, &back);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 0);

    EXPECT_EQ(back.mode, FogMode::ExponentialSquared);
    EXPECT_FLOAT_EQ(back.distance.colour.z, 0.3f);
    EXPECT_FLOAT_EQ(back.distance.start, 12.0f);
    EXPECT_FLOAT_EQ(back.distance.end, 345.0f);
    EXPECT_FLOAT_EQ(back.distance.density, 0.031f);
    EXPECT_TRUE(back.heightEnabled);
    EXPECT_FLOAT_EQ(back.height.fogHeight, 7.5f);
    EXPECT_FLOAT_EQ(back.height.maxOpacity, 0.8f);
    EXPECT_TRUE(back.sunEnabled);
    EXPECT_EQ(back.sun.colour, glm::vec3(0.9f, 0.6f, 0.2f));
    EXPECT_FLOAT_EQ(back.sun.exponent, 9.0f);
    EXPECT_FLOAT_EQ(back.sun.startDistance, 21.0f);
    EXPECT_FLOAT_EQ(back.volumetric.extinction, 0.02f);
    EXPECT_FLOAT_EQ(back.volumetric.anisotropy, 0.45f);
    EXPECT_TRUE(back.volumetric.noise.enabled);
    EXPECT_EQ(back.volumetric.noise.octaves, 4);
    EXPECT_FLOAT_EQ(back.godRays.intensity, 1.7f);
    ASSERT_EQ(back.volumes.size(), 1u);
    EXPECT_EQ(back.volumes[0].shape, FogVolumeShape::Sphere);
    EXPECT_FLOAT_EQ(back.volumes[0].center.y, 2.0f);
    EXPECT_FLOAT_EQ(back.volumes[0].halfExtents.x, 4.0f);
    EXPECT_FLOAT_EQ(back.volumes[0].density, 0.9f);
    EXPECT_FLOAT_EQ(back.volumes[0].animSpeed, 0.25f);
}

// A scene saved without a fog block (an older file) loads as "no fog", so the
// previous scene's fog does not carry over.
TEST_F(SceneSerializerTest, SceneWithoutFogBlockLoadsAsNoFog)
{
    Scene scene("NoFog");
    ResourceManager resources;
    const fs::path path = m_testDir / "nofog.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);

    Scene loaded;
    FogSceneSettings back;
    back.mode = FogMode::Linear;
    back.volumes.push_back(FogVolume{});
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, path, resources, nullptr, nullptr,
                                           nullptr, &back).success);
    EXPECT_EQ(back.mode, FogMode::None);
    EXPECT_TRUE(back.volumes.empty());
}

// 3D_E-1097, 3D_E-1143: a scene with damaged plants opens. What is damaged is
// left out and counted; the rest is there.
TEST_F(SceneSerializerTest, DamagedEnvironmentStillOpens_1097_1143)
{
    Scene scene("Garden");
    scene.createEntity("Bench");
    ResourceManager resources;
    FoliageManager foliage;
    for (float x : {1.0f, 2.0f})
    {
        TreeInstance tree;
        tree.position = glm::vec3(x, 0.0f, 1.0f);
        foliage.placeTree(tree, 0.0f);
    }
    const fs::path path = m_testDir / "garden.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, &foliage).success);

    nlohmann::json j;
    {
        std::ifstream in(path);
        j = nlohmann::json::parse(in);
    }
    j["environment"]["chunks"][0]["trees"][0]["pos"] = "here";
    j["environment"]["chunks"][0]["foliage"]["grass"] = nlohmann::json::array();
    {
        std::ofstream out(path);
        out << j.dump();
    }

    Scene loaded;
    FoliageManager loadedFoliage;
    const SceneSerializerResult result =
        SceneSerializer::loadScene(loaded, path, resources, &loadedFoliage);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 2);
    EXPECT_NE(loaded.findEntity("Bench"), nullptr);
    EXPECT_EQ(treeCount(loadedFoliage), 1u);
}

// A block that is not a table at all is reported, not taken for an absent one.
TEST_F(SceneSerializerTest, WrongTypedBlocksAreReported_1097_1143)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = "Broken";
    j["entities"] = nlohmann::json::array();
    j["environment"] = "gone";
    j["terrain"] = 7;
    const fs::path path = m_testDir / "broken.scene";
    {
        std::ofstream out(path);
        out << j.dump();
    }

    Scene scene;
    ResourceManager resources;
    FoliageManager foliage;
    Terrain terrain;
    const SceneSerializerResult result =
        SceneSerializer::loadScene(scene, path, resources, &foliage, &terrain);
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 2);
}

// 3D_E-1097: a number no double can hold makes the JSON reader throw something
// other than a parse error. The load fails with a message; nothing escapes.
TEST_F(SceneSerializerTest, HugeNumberFailsTheLoadWithoutThrowing_1097)
{
    const fs::path path = m_testDir / "huge.scene";
    {
        std::ofstream out(path);
        out << R"({"vestige_scene": {"format_version": 1, "name": "Huge"},)"
            << R"( "entities": [], "environment": {"x": 1e999}})";
    }
    Scene scene("Kept");
    ResourceManager resources;
    SceneSerializerResult result;
    ASSERT_NO_THROW(result = SceneSerializer::loadScene(scene, path, resources));
    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.errorMessage.empty());
    EXPECT_EQ(scene.getName(), "Kept");
}

// 3D_E-1098: one bad terrain setting costs the terrain, not the scene.
TEST_F(SceneSerializerResetGlTest, BadTerrainSpacingStillOpensTheScene_1098)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = "Squashed";
    j["entities"] = nlohmann::json::array();
    j["terrain"]["width"] = 33;
    j["terrain"]["depth"] = 33;
    j["terrain"]["spacingX"] = 0.0;
    const fs::path path = m_dir / "squashed.scene";
    {
        std::ofstream out(path);
        out << j.dump();
    }
    Scene scene;
    ResourceManager resources;
    Terrain terrain;
    const SceneSerializerResult result = SceneSerializer::loadScene(
        scene, path, resources, nullptr, &terrain, nullptr);
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 1);
    EXPECT_FALSE(terrain.isInitialized());
}

// A side file the scene names but that is gone leaves flat ground and says so.
TEST_F(SceneSerializerResetGlTest, MissingTerrainSideFileIsReported_1097)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["vestige_scene"]["name"] = "Flat";
    j["entities"] = nlohmann::json::array();
    j["terrain"]["width"] = 33;
    j["terrain"]["depth"] = 33;
    j["terrain"]["heightmap_file"] = "flat.heightmap.1-1.r32";
    const fs::path path = m_dir / "flat.scene";
    {
        std::ofstream out(path);
        out << j.dump();
    }
    Scene scene;
    ResourceManager resources;
    Terrain terrain;
    const SceneSerializerResult result = SceneSerializer::loadScene(
        scene, path, resources, nullptr, &terrain, nullptr);
    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 1);
    EXPECT_TRUE(terrain.isInitialized());
}

// 3D_E-1187: an autosave is written while the user goes on editing, so it must
// hold the scene as it was when it started.
TEST_F(SceneSerializerTest, SnapshotIsUntouchedByLaterEdits_1187)
{
    Scene scene("Garden");
    scene.createEntity("Bench");
    ResourceManager resources;
    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(1.0f, 0.0f, 1.0f);
    foliage.placeTree(tree, 0.0f);

    const auto snapshot = SceneSerializer::takeSnapshot(
        scene, resources, &foliage, nullptr, nullptr, nullptr);
    scene.createEntity("Late");
    foliage.clear();
    const fs::path path = m_testDir / "snapshot.scene";
    ASSERT_TRUE(SceneSerializer::writeSnapshot(*snapshot, path).success);

    Scene loaded;
    FoliageManager loadedFoliage;
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, path, resources, &loadedFoliage).success);
    EXPECT_EQ(loaded.getName(), "Garden");
    EXPECT_NE(loaded.findEntity("Bench"), nullptr);
    EXPECT_EQ(loaded.findEntity("Late"), nullptr);
    EXPECT_EQ(treeCount(loadedFoliage), 1u);
}

// 3D_E-1370: an object switched off in the editor is still off in the file. A
// file from before the key was kept has none, and everything in it is on.
TEST_F(SceneSerializerTest, AnEntitySwitchedOffStaysOff_1370)
{
    Scene scene("Switches");
    Entity* off = scene.createEntity("Off");
    off->setActive(false);
    off->addChild(std::make_unique<Entity>("OffChild"))->setActive(false);
    scene.createEntity("On");
    ResourceManager resources;
    const fs::path path = m_testDir / "switches.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);

    Scene loaded;
    const SceneSerializerResult result = SceneSerializer::loadScene(loaded, path, resources);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 0);
    ASSERT_NE(loaded.findEntity("Off"), nullptr);
    EXPECT_FALSE(loaded.findEntity("Off")->isActive());
    EXPECT_FALSE(loaded.findEntity("OffChild")->isActive());
    EXPECT_TRUE(loaded.findEntity("On")->isActive());

    const auto saved = nlohmann::json::parse(SceneSerializer::serializeToString(scene, resources));
    EXPECT_FALSE(saved["entities"][1].contains("active")) << "only a switched-off one says so";
}

// 3D_E-1534: 1e39 is a good JSON number and infinite as a float. Infinity is
// saved as null, so the next load had nothing to read.
TEST_F(SceneSerializerTest, ANumberTooLargeForAFloatStaysFinite_1534)
{
    Scene scene("Huge");
    scene.createEntity("Bench")->transform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    ResourceManager resources;
    FogSceneSettings fog;
    fog.distance.start = 12.0f;
    const fs::path path = m_testDir / "huge_numbers.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, nullptr,
                                           nullptr, &fog).success);
    nlohmann::json j;
    {
        std::ifstream in(path);
        j = nlohmann::json::parse(in);
    }
    j["entities"][0]["transform"]["position"] = {1.0, 1e39, 3.0};
    j["entities"][0]["components"]["PointLight"]["linear"] = 1e39;
    j["fog"]["distance"]["end"] = 1e39;
    j["fog"]["distance"]["colour"] = {0.5, 1e39, 0.5};
    j["fog"]["volumetric"]["noise"]["octaves"] = 1e30;
    std::ofstream(path) << j.dump();

    Scene loaded;
    FogSceneSettings back;
    SceneSerializerResult result = SceneSerializer::loadScene(
        loaded, path, resources, nullptr, nullptr, nullptr, &back);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 4) << "the position, the light and two fog values";
    EXPECT_FLOAT_EQ(back.distance.start, 12.0f);
    EXPECT_FLOAT_EQ(back.distance.end, FogParams{}.end);
    EXPECT_EQ(back.distance.colour, FogParams{}.colour);
    EXPECT_EQ(back.volumetric.noise.octaves, 5);

    // Saved again, there is nothing left to complain about.
    ASSERT_TRUE(SceneSerializer::saveScene(loaded, path, resources, nullptr, nullptr,
                                           nullptr, &back).success);
    result = SceneSerializer::loadScene(loaded, path, resources, nullptr, nullptr, nullptr, &back);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 0);
    EXPECT_NE(loaded.findEntity("Bench")->getComponent<PointLightComponent>(), nullptr);
}

// 3D_E-1749: ground that opens flat because its heights are gone says so, also
// when the file's name is damaged or the scene is from before it was named.
TEST_F(SceneSerializerResetGlTest, TerrainWithoutItsHeightsIsReported_1749)
{
    nlohmann::json j;
    j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    j["entities"] = nlohmann::json::array();
    j["terrain"]["width"] = 33;
    j["terrain"]["depth"] = 33;
    nlohmann::json wrongType = j;
    wrongType["terrain"]["heightmap_file"] = 7;

    const std::pair<nlohmann::json, const char*> cases[] = {
        {wrongType, "heightmap_file is not a file name"},
        {j, "old.heightmap.r32"},
    };
    for (const auto& [content, named] : cases)
    {
        const fs::path path = m_dir / "old.scene";
        std::ofstream(path) << content.dump();
        Logger::clearEntries();
        Scene scene;
        ResourceManager resources;
        Terrain terrain;

        const SceneSerializerResult result = SceneSerializer::loadScene(
            scene, path, resources, nullptr, &terrain, nullptr);

        EXPECT_TRUE(result.success) << result.errorMessage;
        EXPECT_EQ(result.warningCount, 1) << named;
        EXPECT_GE(Testing::countWarningsContaining(named), 1u) << named;
        EXPECT_TRUE(terrain.isInitialized());
    }
}

// 3D_E-1749: a damaged name is reported, and the heights a scene from before
// they were named has beside it are still used.
TEST_F(SceneSerializerResetGlTest, ADamagedHeightmapNameStillFindsTheOlderFile_1749)
{
    Scene scene("Old");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    terrain.setRawHeight(4, 4, 0.75f);
    const fs::path path = m_dir / "old.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, &terrain).success);
    ASSERT_TRUE(terrain.saveHeightmap(m_dir / "old.heightmap.r32"));
    nlohmann::json j;
    std::ifstream(path) >> j;
    j["terrain"]["heightmap_file"] = nullptr;
    std::ofstream(path) << j.dump();

    Terrain loaded;
    const SceneSerializerResult result =
        SceneSerializer::loadScene(scene, path, resources, nullptr, &loaded);

    EXPECT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 1);
    EXPECT_FLOAT_EQ(loaded.getRawHeight(4, 4), 0.75f);
}

// 3D_E-1432: a mesh the author hid stays hidden.
TEST_F(SceneSerializerResetGlTest, AHiddenMeshStaysHidden_1432)
{
    Scene scene("House");
    ResourceManager resources;
    for (const char* name : {"Hidden", "Shown"})
    {
        scene.createEntity(name)->addComponent<MeshRenderer>(resources.getCubeMesh(), nullptr);
    }
    scene.findEntity("Hidden")->getComponent<MeshRenderer>()->setEnabled(false);
    const fs::path path = m_dir / "house.scene";
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);

    Scene loaded;
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, path, resources).success);

    const auto* hidden = loaded.findEntity("Hidden")->getComponent<MeshRenderer>();
    const auto* shown = loaded.findEntity("Shown")->getComponent<MeshRenderer>();
    ASSERT_NE(hidden, nullptr);
    ASSERT_NE(shown, nullptr);
    EXPECT_NE(hidden->getMesh(), nullptr);
    EXPECT_FALSE(hidden->isEnabled());
    EXPECT_TRUE(shown->isEnabled());
}

// 3D_E-1767: Save reads the glow from the renderer, and Open gives it back.
TEST_F(SceneSerializerResetGlTest, TheSunGlowGoesFromTheRendererAndBack_1767)
{
    EventBus bus;
    Renderer source(bus);
    SunInscatterParams glow;
    glow.colour = glm::vec3(0.25f, 0.5f, 0.75f);
    glow.exponent = 9.0f;
    glow.startDistance = 42.0f;
    source.setSunInscatterEnabled(true);
    source.setSunInscatterParams(glow);

    Renderer target(bus);
    ASSERT_FALSE(target.isSunInscatterEnabled());
    applyFogSettings(captureFogSettings(source), target);

    EXPECT_TRUE(target.isSunInscatterEnabled());
    EXPECT_EQ(target.getSunInscatterParams().colour, glow.colour);
    EXPECT_FLOAT_EQ(target.getSunInscatterParams().exponent, 9.0f);
    EXPECT_FLOAT_EQ(target.getSunInscatterParams().startDistance, 42.0f);
}

// 3D_E-1767: a scene from before the sun glow was saved opens without it, as
// it did, also after a scene that has it.
TEST_F(SceneSerializerTest, AFogBlockWithoutTheSunGlowLeavesItOff_1767)
{
    nlohmann::json saved = {{"fog", fogSettingsToJson(FogSceneSettings{})}};
    ASSERT_EQ(saved["fog"].erase("sun"), 1u);
    FogSceneSettings back;
    back.sunEnabled = true;
    EXPECT_EQ(fogSettingsFromJson(saved, back), 0);
    EXPECT_FALSE(back.sunEnabled);
    EXPECT_FLOAT_EQ(back.sun.exponent, SunInscatterParams{}.exponent);
}
