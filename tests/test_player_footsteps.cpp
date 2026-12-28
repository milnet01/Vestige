// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_player_footsteps.cpp
/// @brief 3D_E-1468: the player's steps and landings are heard with either
///        controller. The default one is driven by real key events on a hidden
///        window; the sounds are counted on OpenAL's null device (POSIX only,
///        as the device helper is).
#include "audio/audio_engine.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "core/system_registry.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "test_helpers.h"
#include "input/input_bindings.h"
#include "physics/physics_character_controller.h"
#include "physics/physics_world.h"
#include "renderer/camera.h"
#include "systems/audio_system.h"
#include "systems/character_system.h"
#include "systems/footstep_system.h"
#include "systems/impact_audio_system.h"

#include <GLFW/glfw3.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

using namespace Vestige;

namespace
{

constexpr float kFrame = 1.0f / 60.0f;
constexpr int kForwardKey = 17;  // any scancode: the test binds it itself

/// Needs GLFW for a window, whose key callback stands in for the keyboard.
class PlayerFootsteps : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped()) return;
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        m_window.reset(glfwCreateWindow(64, 64, "player", nullptr, nullptr));
        ASSERT_NE(m_window, nullptr);
        m_input = std::make_unique<InputManager>(m_window.get(), m_engine.getEventBus());
        m_player = std::make_unique<FirstPersonController>(m_camera, *m_input);
        InputAction forward;
        forward.id = MovementActions::Forward;
        forward.primary = InputBinding::scancode(kForwardKey);
        m_bindings.addAction(forward);
        m_player->setActionMap(&m_bindings);
    }

    void holdForward(bool down)
    {
        const GLFWkeyfun callback = glfwSetKeyCallback(m_window.get(), nullptr);
        glfwSetKeyCallback(m_window.get(), callback);
        callback(m_window.get(), GLFW_KEY_W, kForwardKey, down ? GLFW_PRESS : GLFW_RELEASE, 0);
    }

    void giveTerrain()
    {
        ASSERT_TRUE(m_terrain.initialize(TerrainConfig{}));  // flat, at height 0
        m_camera.setPosition(glm::vec3(100.0f, 1.7f, 100.0f));
        m_player->setTerrain(&m_terrain);
    }

    struct WindowDeleter
    {
        void operator()(GLFWwindow* window) const { glfwDestroyWindow(window); }
    };
    Engine m_engine;
    Camera m_camera{glm::vec3(0.0f, 1.7f, 0.0f)};
    Terrain m_terrain;
    InputActionMap m_bindings;
    std::unique_ptr<GLFWwindow, WindowDeleter> m_window;
    std::unique_ptr<InputManager> m_input;
    std::unique_ptr<FirstPersonController> m_player;
};

}  // namespace

TEST_F(PlayerFootsteps, TheDefaultControllerReportsHowItReallyMoves)
{
    giveTerrain();
    holdForward(true);
    m_player->update(kFrame);
    EXPECT_GT(glm::length(m_player->getLinearVelocity()), 2.9f) << "flying";
    EXPECT_FALSE(m_player->isOnGround()) << "nobody walks while flying";

    m_player->setWalkMode(true);
    for (int i = 0; i < 5; ++i) m_player->update(kFrame);
    EXPECT_NEAR(glm::length(m_player->getLinearVelocity()), 3.0f, 0.01f);
    EXPECT_TRUE(m_player->isOnGround());
    EXPECT_NEAR(m_player->getFeetPosition().y, 0.0f, 1e-3f);

    // Pressed against a wall the player stands still.
    const glm::vec3 body = m_camera.getPosition() - glm::vec3(0.0f, 0.85f, 0.0f);
    const glm::vec3 ahead = glm::normalize(
        glm::vec3(m_camera.getFront().x, 0.0f, m_camera.getFront().z));
    const std::vector<AABB> wall = {
        AABB::fromCenterSize(body + ahead * 0.85f, glm::vec3(1.0f))};
    for (int i = 0; i < 30; ++i) m_player->update(kFrame, wall);
    EXPECT_LT(glm::length(m_player->getLinearVelocity()), 0.1f);

    m_player->setEnabled(false);
    m_player->update(kFrame);
    EXPECT_EQ(m_player->getLinearVelocity(), glm::vec3(0.0f));
}

TEST_F(PlayerFootsteps, WalkingOffAHeightIsAFallUntilTheGroundIsReached)
{
    giveTerrain();
    m_camera.setPosition(glm::vec3(100.0f, 4.7f, 100.0f));
    m_player->setWalkMode(true);
    m_player->update(kFrame);
    EXPECT_FALSE(m_player->isOnGround());
    EXPECT_LT(m_player->getLinearVelocity().y, -1.5f);
    for (int i = 0; i < 120; ++i) m_player->update(kFrame);
    EXPECT_TRUE(m_player->isOnGround());
}

#ifndef _WIN32

namespace
{

/// The player's sounds: a floor, the two controllers and the footstep system.
class PlayerFootstepSounds : public PlayerFootsteps
{
protected:
    void SetUp() override
    {
        PlayerFootsteps::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        SystemRegistry& systems = m_engine.getSystemRegistry();
        m_audio = systems.registerSystem<AudioSystem>();
        if (!TestAudio::openNullAudioDevice(m_audio->getAudioEngine()))
        {
            GTEST_SKIP() << "no OpenAL device could be opened";
        }
        ASSERT_TRUE(world().initialize());
        const JPH::BodyID floor = world().createStaticBody(
            new JPH::BoxShape(JPH::Vec3(400.0f, 0.5f, 400.0f)), glm::vec3(0.0f, -0.5f, 0.0f));
        ASSERT_FALSE(floor.IsInvalid());
        world().setBodyTags(floor, 0u, SurfaceMaterial::Stone);
        m_character = &systems.registerSystem<CharacterSystem>()->getPhysicsCharController();
        m_steps.initialize(m_engine);
        m_steps.setWalker(m_player.get());
    }

    void TearDown() override
    {
        m_steps.shutdown();
        if (m_character != nullptr) m_character->shutdown();
        if (m_audio != nullptr) m_audio->getAudioEngine().shutdown();
        world().shutdown();
    }

    PhysicsWorld& world() { return m_engine.getPhysicsWorld(); }

    /// Frames with the default controller; returns how many sounds they made.
    int walk(int frames)
    {
        const auto before = m_audio->getAudioEngine().synthesisCount();
        for (int i = 0; i < frames; ++i)
        {
            m_steps.update(kFrame);
            m_player->update(kFrame);
        }
        return static_cast<int>(m_audio->getAudioEngine().synthesisCount() - before);
    }

    /// Lays the ground plane of every scene at @a height over the floor.
    void layStandInOnTheFloor(float height)
    {
        world().setStandInGround(world().createStaticBody(
            new JPH::BoxShape(JPH::Vec3(500.0f, 0.5f, 500.0f)), glm::vec3(0.0f, height - 0.5f, 0.0f)));
    }

    /// The floor is stone; everything else sounds for a shorter time.
    void giveStoneTheLongestSound()
    {
        const auto bank = std::filesystem::temp_directory_path() / "vestige_player_steps_bank.json";
        const Testing::ScopedTempFiles files({bank.string()});
        std::ofstream(bank) << R"({"version": 1, "materials": {
            "stone":   {"model": "modal", "modes": [{"f": 500, "d": 1, "g": 1}], "durSec": 0.3},
            "wood":    {"model": "modal", "modes": [{"f": 500, "d": 1, "g": 1}], "durSec": 0.05},
            "default": {"model": "modal", "modes": [{"f": 500, "d": 1, "g": 1}], "durSec": 0.05}}})";
        ASSERT_TRUE(m_audio->getAudioEngine().loadSynthBank(bank.string()));
        m_audio->getAudioEngine().setMixMonitorActive(true);
    }

    /// Whether stone sounded since the last call: its sound is the longest.
    bool stoneWasHeard()
    {
        AudioMixMonitor& monitor = m_audio->getAudioEngine().mixMonitor();
        monitor.flushFrame();
        const std::size_t samples = monitor.ring(AudioBus::Sfx).size();
        monitor.setActive(false);  // forgets them
        monitor.setActive(true);
        return samples > Procedural::kSynthSampleRate / 10;
    }

    AudioSystem* m_audio = nullptr;
    PhysicsCharacterController* m_character = nullptr;
    FootstepSystem m_steps;
};

}  // namespace

TEST_F(PlayerFootstepSounds, WalkingInTheDefaultModeIsHeard)
{
    giveTerrain();
    m_player->setWalkMode(true);
    EXPECT_EQ(walk(120), 0) << "standing still";

    holdForward(true);
    // Four seconds at 3 m/s with a stride of about 1.39 m.
    EXPECT_NEAR(walk(240), 8, 1);

    m_player->setWalkMode(false);
    EXPECT_EQ(walk(240), 0) << "flying";
}

TEST_F(PlayerFootstepSounds, LandingInTheDefaultModeIsHeardOnce)
{
    giveTerrain();
    m_camera.setPosition(glm::vec3(100.0f, 4.7f, 100.0f));
    m_player->setWalkMode(true);
    EXPECT_EQ(walk(240), 1);
}

TEST_F(PlayerFootstepSounds, AWalkOnThinAirIsSilent)
{
    m_camera.setPosition(glm::vec3(0.0f, 30.0f, 0.0f));  // no terrain: it keeps its height
    m_player->setWalkMode(true);
    holdForward(true);
    EXPECT_EQ(walk(240), 0);
}

TEST_F(PlayerFootstepSounds, ThePhysicsCharacterStillStepsAndLands)
{
    ASSERT_TRUE(m_character->initialize(world(), glm::vec3(0.0f, 0.05f, 0.0f)));
    m_steps.setWalker(nullptr);
    const auto frames = [this](int count, const glm::vec3& velocity)
    {
        const auto before = m_audio->getAudioEngine().synthesisCount();
        for (int i = 0; i < count; ++i)
        {
            world().update(kFrame, [&](float dt) { m_character->update(dt, velocity); });
            m_steps.update(kFrame);
        }
        return static_cast<int>(m_audio->getAudioEngine().synthesisCount() - before);
    };
    EXPECT_EQ(frames(60, glm::vec3(0.0f)), 0);
    EXPECT_NEAR(frames(240, glm::vec3(3.0f, 0.0f, 0.0f)), 8, 1);
    frames(60, glm::vec3(0.0f));
    m_character->setPosition(m_character->getPosition() + glm::vec3(0.0f, 3.0f, 0.0f));
    EXPECT_EQ(frames(180, glm::vec3(0.0f)), 1) << "the landing";
}

// 3D_E-1791: the ground plane lies in the surface of a floor at y = 0, and the
// steps on such a floor were those of bare ground.
TEST_F(PlayerFootstepSounds, AStepOnAFloorAtTheGroundPlanesHeightSoundsOfTheFloor)
{
    giveStoneTheLongestSound();
    layStandInOnTheFloor(0.01f);  // so the foot meets it first, and not by chance
    ASSERT_TRUE(m_character->initialize(world(), glm::vec3(0.0f, 0.05f, 0.0f)));
    m_steps.setWalker(nullptr);
    const AudioEngine& device = m_audio->getAudioEngine();
    for (int i = 0; i < 240 && device.synthesisCount() == 0; ++i)
    {
        world().update(kFrame, [&](float dt) { m_character->update(dt, glm::vec3(3.0f, 0.0f, 0.0f)); });
        m_steps.update(kFrame);
    }
    ASSERT_EQ(device.synthesisCount(), 1u);
    EXPECT_TRUE(stoneWasHeard()) << "with the physics character";

    m_steps.setWalker(m_player.get());
    m_player->setWalkMode(true);
    holdForward(true);
    ASSERT_GE(walk(60), 1);
    EXPECT_TRUE(stoneWasHeard()) << "with the default controller";
}

TEST_F(PlayerFootstepSounds, ABoxDroppedOnSuchAFloorSoundsAsWithoutThePlane)
{
    giveStoneTheLongestSound();
    ImpactAudioSystem impacts;
    world().setEventBus(m_engine.getEventBus());
    ASSERT_TRUE(impacts.initialize(m_engine));
    const auto soundsOfADrop = [&]
    {
        const auto before = m_audio->getAudioEngine().synthesisCount();
        const JPH::BodyID box = world().createDynamicBody(
            new JPH::BoxShape(JPH::Vec3(0.25f, 0.25f, 0.25f)), glm::vec3(0.0f, 1.2f, 0.0f));
        world().setBodyTags(box, 0u, SurfaceMaterial::Wood);
        for (int i = 0; i < 120; ++i)
        {
            world().update(kFrame);
            impacts.update(kFrame);
        }
        world().destroyBody(box);
        return m_audio->getAudioEngine().synthesisCount() - before;
    };
    const auto onTheFloor = soundsOfADrop();
    EXPECT_GE(onTheFloor, 1u);
    EXPECT_TRUE(stoneWasHeard());
    layStandInOnTheFloor(0.0f);
    EXPECT_EQ(soundsOfADrop(), onTheFloor) << "the plane has no sound of its own there";
    EXPECT_TRUE(stoneWasHeard());
    impacts.shutdown();
}

// 3D_E-1790: a pile of falling objects took every voice, and the player walked
// in silence.
TEST_F(PlayerFootstepSounds, ThePlayersStepsAreHeardThroughACollapse)
{
    giveTerrain();
    m_player->setWalkMode(true);
    AudioEngine& device = m_audio->getAudioEngine();
    for (int i = 0; i < AudioEngine::MAX_SOURCES + AudioEngine::STRIKE_SOURCES; ++i)
    {
        ASSERT_NE(device.playSynth(SurfaceMaterial::Stone, 15.0f, m_camera.getPosition()), 0u);
    }
    holdForward(true);
    EXPECT_GE(walk(60), 1);
}

#endif  // _WIN32
