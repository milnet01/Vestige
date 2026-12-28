// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_nav_mesh_bake_job.cpp
/// @brief The editor's navmesh bake runs off the main thread (C-302):
///        progress, one bake at a time, and cancel, scene change and shutdown
///        while it runs.
#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"

#include "core/engine.h"
#include "core/job_system.h"
#include "core/system_events.h"
#include "editor/panels/navigation_panel.h"
#include "navigation/nav_mesh_bake_job.h"
#include "renderer/mesh.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/navigation_system.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

namespace Vestige::Test
{
namespace
{

/// A flat square floor of 20 m.
NavMeshGeometry floorGeometry()
{
    NavMeshGeometry geometry;
    geometry.meshes.push_back({{{-10, 0, -10}, {-10, 0, 10}, {10, 0, 10}, {10, 0, -10}},
                               {0, 1, 2, 0, 2, 3}});
    geometry.instances.push_back({0, glm::mat4(1.0f)});
    return geometry;
}

/// Calls @a isDone, draining the main-thread queue, until it is true or a
/// minute has passed.
bool waitFor(JobSystem& jobs, const std::function<bool()>& isDone)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < deadline)
    {
        jobs.drainMainThreadQueue();
        if (isDone())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

/// Holds a bake on its worker after the first step until released, for 30 s at
/// most. Shared with the worker, which may outlive the test's own handle.
struct StepGate
{
    std::atomic<bool> paused{false};
    std::atomic<bool> released{false};
    std::atomic<bool> left{false};  ///< The worker went on.
    std::atomic<int> steps{0};

    static std::function<void(int)> hook(const std::shared_ptr<StepGate>& gate)
    {
        return [gate](int done)
        {
            gate->steps.store(done);
            if (done != 1)
            {
                return;
            }
            gate->paused.store(true);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (!gate->released.load() && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            gate->left.store(true);
        };
    }
};

} // namespace

TEST(NavMeshBakeJobTest, TheMainThreadGoesOnWhileItBakes)
{
    JobSystem jobs(JobSystemConfig{2});
    NavMeshBakeJob job;
    const auto gate = std::make_shared<StepGate>();
    ASSERT_TRUE(job.start(floorGeometry(), {}, jobs, StepGate::hook(gate)));
    ASSERT_TRUE(waitFor(jobs, [&] { return gate->paused.load(); }));

    EXPECT_TRUE(job.isBaking());
    EXPECT_EQ(job.stepsDone(), 1);
    EXPECT_FALSE(job.takeResult().has_value());
    EXPECT_FALSE(job.start(floorGeometry(), {}, jobs)) << "one bake at a time";

    gate->released.store(true);
    std::optional<NavMeshBuildResult> result;
    ASSERT_TRUE(waitFor(jobs, [&] { result = job.takeResult(); return result.has_value(); }));
    EXPECT_NE(result->navMesh, nullptr);
    EXPECT_GT(result->polyCount, 0);
    EXPECT_EQ(gate->steps.load(), NavMeshBuildProgress::STEP_COUNT);
    EXPECT_FALSE(job.isActive());
}

TEST(NavMeshBakeJobTest, ACancelledBakeStopsAndGivesNothing)
{
    JobSystem jobs(JobSystemConfig{2});
    NavMeshBakeJob job;
    const auto gate = std::make_shared<StepGate>();
    ASSERT_TRUE(job.start(floorGeometry(), {}, jobs, StepGate::hook(gate)));
    ASSERT_TRUE(waitFor(jobs, [&] { return gate->paused.load(); }));

    job.cancel();
    EXPECT_FALSE(job.isBaking());
    EXPECT_TRUE(job.isActive()) << "its worker still runs";
    EXPECT_FALSE(job.start(floorGeometry(), {}, jobs));

    gate->released.store(true);
    ASSERT_TRUE(waitFor(jobs, [&] { return !job.isActive(); }));
    EXPECT_EQ(gate->steps.load(), 1) << "it went on after the cancel";
    EXPECT_FALSE(job.takeResult().has_value());
    EXPECT_TRUE(job.start(floorGeometry(), {}, jobs)) << "and another may start";
}

TEST(NavMeshBakeJobTest, DestroyingItMidBakeDoesNotWait)
{
    JobSystem jobs(JobSystemConfig{2});
    const auto gate = std::make_shared<StepGate>();
    {
        NavMeshBakeJob job;
        ASSERT_TRUE(job.start(floorGeometry(), {}, jobs, StepGate::hook(gate)));
        ASSERT_TRUE(waitFor(jobs, [&] { return gate->paused.load(); }));
    }
    EXPECT_FALSE(gate->left.load()) << "the destructor waited for its worker";
    gate->released.store(true);
}

/// The system in an engine, with a scene that has a floor.
class NavigationBakeTest : public GLTestFixture
{
protected:
    Engine m_engine;
    NavigationSystem* m_system = nullptr;
    Scene* m_scene = nullptr;
    SubscriptionId m_bakedSub = 0;
    int m_bakedEvents = 0;
    std::shared_ptr<std::atomic<bool>> m_held = std::make_shared<std::atomic<bool>>(false);

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_engine.getSceneManager().attachEventBus(m_engine.getEventBus());
        m_scene = m_engine.getSceneManager().createScene("Hall");
        m_engine.getSceneManager().setActiveScene("Hall");
        addFloor();
        m_system = m_engine.getSystemRegistry().registerSystem<NavigationSystem>();
        ASSERT_TRUE(m_engine.getSystemRegistry().initializeAll(m_engine));
        m_engine.getSystemRegistry().subscribeSceneEvents(m_engine.getEventBus());
        m_bakedSub = m_engine.getEventBus().subscribe<NavMeshBakedEvent>(
            [this](const NavMeshBakedEvent&) { ++m_bakedEvents; });
    }

    void TearDown() override
    {
        m_held->store(false);
        if (m_system)
        {
            m_engine.getEventBus().unsubscribe(m_bakedSub);
            m_engine.getSystemRegistry().shutdownAll();
            m_engine.getSystemRegistry().clear();
        }
    }

    void addFloor()
    {
        Entity* floor = m_scene->createEntity("Floor");
        floor->addComponent<MeshRenderer>()->setMesh(
            std::make_shared<Mesh>(Mesh::createPlane(10.0f)));
    }

    /// Keeps every background worker busy, so a bake asked for now waits.
    void holdWorkers()
    {
        m_held->store(true);
        for (int i = 0; i < m_engine.getJobSystem().maxBackgroundInFlight(); ++i)
        {
            m_engine.getJobSystem().submitBackground([held = m_held]()
            {
                while (held->load())
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            });
        }
    }

    void frame() { m_engine.getSystemRegistry().updateAll(1.0f / 60.0f); }

    /// Lets the workers go and runs frames until every queued job is done.
    void finishJobs()
    {
        m_held->store(false);
        auto last = std::make_shared<std::atomic<bool>>(false);
        m_engine.getJobSystem().submitBackground([last]() { last->store(true); });
        EXPECT_TRUE(waitFor(m_engine.getJobSystem(), [&] { frame(); return last->load()
                                                           && !m_system->isBakingNavMesh(); }));
        frame();
    }

    bool hasPath()
    {
        return !m_system->findPath(glm::vec3(-5.0f, 0.0f, 0.0f), glm::vec3(5.0f, 0.0f, 0.0f)).empty();
    }
};

TEST_F(NavigationBakeTest, AFinishedBakeIsInstalledByUpdate)
{
    holdWorkers();
    ASSERT_TRUE(m_system->startBakeNavMesh(*m_scene));
    EXPECT_TRUE(m_system->isBakingNavMesh());
    EXPECT_FALSE(m_system->hasNavMesh());
    EXPECT_FALSE(m_system->startBakeNavMesh(*m_scene)) << "a second click starts no other";

    finishJobs();
    EXPECT_FALSE(m_system->isBakingNavMesh());
    EXPECT_TRUE(m_system->hasNavMesh());
    EXPECT_FALSE(m_system->hasBakeFailed());
    EXPECT_EQ(m_bakedEvents, 1);
    EXPECT_TRUE(hasPath());
}

TEST_F(NavigationBakeTest, LeavingTheSceneDropsTheBake)
{
    holdWorkers();
    ASSERT_TRUE(m_system->startBakeNavMesh(*m_scene));
    {
        Scene::Replacement another(*m_scene);
    }
    EXPECT_FALSE(m_system->isBakingNavMesh());
    finishJobs();
    EXPECT_FALSE(m_system->hasNavMesh()) << "it belongs to the scene that is gone";
    EXPECT_EQ(m_bakedEvents, 0);
}

// Stop puts the same scene back, so a bake begun in Play still fits it.
TEST_F(NavigationBakeTest, LeavingPlayKeepsTheBake)
{
    holdWorkers();
    ASSERT_TRUE(m_system->startBakeNavMesh(*m_scene));
    {
        Scene::Replacement sameAgain(*m_scene, Scene::Replacement::Kind::Restore);
    }
    EXPECT_TRUE(m_system->isBakingNavMesh());
    finishJobs();
    EXPECT_TRUE(m_system->hasNavMesh());
}

TEST_F(NavigationBakeTest, LeavingTheSceneClearsItsNavMesh_1532)
{
    ASSERT_TRUE(m_system->bakeNavMesh(*m_scene));
    Scene other;
    m_engine.getEventBus().publish(SceneUnloadedEvent(&other));
    EXPECT_TRUE(m_system->hasNavMesh()) << "another scene's end is nothing to it";
    {
        Scene::Replacement sameAgain(*m_scene, Scene::Replacement::Kind::Restore);
    }
    EXPECT_TRUE(m_system->hasNavMesh()) << "leaving Play puts the same scene back";
    ASSERT_TRUE(hasPath());

    {
        Scene::Replacement another(*m_scene);
    }
    EXPECT_FALSE(m_system->hasNavMesh()) << "it belongs to the scene that is gone";
    EXPECT_FALSE(hasPath());
}

TEST_F(NavigationBakeTest, ShuttingDownMidBakeIsSafe)
{
    holdWorkers();
    ASSERT_TRUE(m_system->startBakeNavMesh(*m_scene));
    m_engine.getSystemRegistry().shutdownAll();
    m_held->store(false);
    m_engine.getEventBus().publish(SceneUnloadedEvent(m_scene));
    EXPECT_FALSE(m_system->hasNavMesh());
}

// A bake that fails leaves the navmesh in use, and queries on it working. They
// used to go on reading the one it had freed.
TEST_F(NavigationBakeTest, AFailedBakeKeepsTheNavMeshInUse)
{
    ASSERT_TRUE(m_system->bakeNavMesh(*m_scene));
    ASSERT_TRUE(hasPath());

    Scene empty;
    EXPECT_FALSE(m_system->bakeNavMesh(empty));
    EXPECT_TRUE(m_system->hasNavMesh());
    EXPECT_TRUE(hasPath());

    EXPECT_FALSE(m_system->startBakeNavMesh(empty));
    EXPECT_TRUE(m_system->hasBakeFailed());
    EXPECT_TRUE(hasPath());
}

TEST_F(NavigationBakeTest, ThePanelStartsShowsAndCancelsABake)
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 900.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    NavigationPanel panel;
    panel.setOpen(true);
    const auto draw = [&]
    {
        ImGui::NewFrame();
        panel.draw(m_system, m_scene);
        ImGui::Render();
    };
    const auto press = [&](const char* button)
    {
        ImGui::ActivateItemByID(ImGui::FindWindowByName("Navigation")->GetID(button));
        draw();
        draw();
    };
    draw();
    draw();

    holdWorkers();
    press("Bake navmesh");
    EXPECT_TRUE(m_system->isBakingNavMesh());
    press("Cancel bake");
    EXPECT_FALSE(m_system->isBakingNavMesh());
    ImGui::DestroyContext();
    finishJobs();
    EXPECT_FALSE(m_system->hasNavMesh());
}

TEST_F(NavigationBakeTest, ATypedPanelValueStaysInsideItsLimits_1773)
{
    NavigationPanel panel;
    panel.setOpen(true);
    Vestige::Test::PanelDriver ui([&]() { panel.draw(m_system, m_scene); });
    ui.frames(2);
    const auto item = [](const char* label)
    { return Vestige::Test::PanelDriver::idIn("Navigation", label); };
    if (!panel.isVisualizationEnabled())
    {
        ASSERT_TRUE(ui.click(item("Show polygon overlay")));
    }
    ASSERT_TRUE(ui.type(item("Overlay lift (m)"), "40"));
    EXPECT_FLOAT_EQ(panel.getOverlayLift(), 1.0f);
}

} // namespace Vestige::Test
