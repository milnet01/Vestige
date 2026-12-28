// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_acoustic_bake_job.cpp
/// @brief AX3 B5 — the editor's acoustic bake runs off the main thread
///        (AcousticBakeJob): progress, one bake at a time, cancel and shutdown
///        mid-bake, and the up-to-date check a scene load runs.

#include "audio/acoustic_bake_job.h"

#include "audio/acoustic_baker.h"
#include "audio/acoustic_probe_component.h"
#include "core/job_system.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/reverb_system.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

/// A static stone box plus `probeCount` probes inside it, with live bodies.
void buildRoom(Scene& scene, PhysicsWorld& world, int probeCount)
{
    Entity* box = scene.createEntity("room");
    auto* rb = box->addComponent<RigidBody>();
    rb->motionType = BodyMotionType::STATIC;
    rb->shapeSize = glm::vec3(4.0f, 2.5f, 5.0f);
    rb->surfaceMaterial = SurfaceMaterial::Stone;
    for (int i = 0; i < probeCount; ++i)
    {
        Entity* probe = scene.createEntity("probe");
        probe->transform.position = glm::vec3(-3.0f + 0.4f * static_cast<float>(i), 1.0f, 0.5f);
        probe->addComponent<AcousticProbeComponent>();
    }
    scene.update(0.0f);  // world matrices, for the body and the probe positions
    rb->createBody(world);
}

/// Adds a second static box: changed geometry for the up-to-date check.
void addPillar(Scene& scene, PhysicsWorld& world)
{
    Entity* pillar = scene.createEntity("pillar");
    pillar->transform.position = glm::vec3(1.0f, 0.0f, -2.0f);
    auto* rb = pillar->addComponent<RigidBody>();
    rb->motionType = BodyMotionType::STATIC;
    rb->shapeSize = glm::vec3(0.3f, 2.0f, 0.3f);
    rb->surfaceMaterial = SurfaceMaterial::Wood;
    scene.update(0.0f);
    rb->createBody(world);
}

/// Drives the main-thread queue until the job's result arrives (or 60 s pass).
std::shared_ptr<const AcousticBakeResult> waitForResult(AcousticBakeJob& job, JobSystem& jobs)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < deadline)
    {
        jobs.drainMainThreadQueue();
        if (std::shared_ptr<const AcousticBakeResult> r = job.takeResult())
        {
            return r;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return nullptr;
}

/// Drives the main-thread queue until the job is no longer active (60 s cap).
bool waitUntilIdle(AcousticBakeJob& job, JobSystem& jobs)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (job.isActive() && std::chrono::steady_clock::now() < deadline)
    {
        jobs.drainMainThreadQueue();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return !job.isActive();
}

/// File names in `dir`, sorted (empty when it does not exist).
std::vector<std::string> listFiles(const fs::path& dir)
{
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        names.push_back(it->path().filename().string());
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<char> readBytes(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

/// Pauses a bake on its worker after the first probe until released, so a
/// test can act while the bake is certainly mid-way. Waits at most 30 s.
struct ProbeGate
{
    std::atomic<bool> paused{ false };
    std::atomic<bool> released{ false };

    std::function<void(int)> hook()
    {
        return [this](int done)
        {
            if (done != 1)
            {
                return;
            }
            paused.store(true);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (!released.load() && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
    }

    bool waitPaused() const
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        while (!paused.load() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return paused.load();
    }
};

fs::path freshDir(const char* leaf)
{
    const fs::path d = fs::temp_directory_path()
        / ("vestige_ax3_bake_job_" + Testing::vestigeTestStamp() + "_" + leaf);
    fs::remove_all(d);
    return d;
}

bool anyTemporaryFile(const fs::path& dir)
{
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->path().extension() == ".tmp")
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST(AcousticBakeJob, BakesInTheBackgroundAndReportsProgress)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 3);
    JobSystem jobs(JobSystemConfig{ 2 });
    const fs::path dir = freshDir("progress");

    AcousticBakeJob job;
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
    EXPECT_TRUE(job.isActive());
    EXPECT_EQ(job.probesTotal(), 3);

    // The result is not collected yet, so the count stays readable after the
    // worker ends: progress must show at least one baked probe first.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (job.probesDone() < 1 && std::chrono::steady_clock::now() < deadline)
    {
        jobs.drainMainThreadQueue();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_GE(job.probesDone(), 1) << "progress never rose before the result was collected";
    EXPECT_LE(job.probesDone(), 3);

    const std::shared_ptr<const AcousticBakeResult> r = waitForResult(job, jobs);
    ASSERT_NE(r, nullptr) << "the background bake never finished";
    EXPECT_TRUE(r->ok);
    EXPECT_FALSE(r->upToDate);
    EXPECT_EQ(r->probes.size(), 3u);
    EXPECT_FALSE(job.isActive());
    EXPECT_EQ(job.probesDone(), 0);  // idle again
    EXPECT_TRUE(fs::exists(dir / "acoustics_index.json"));
    for (const BakedProbeRecord& p : r->probes)
    {
        EXPECT_TRUE(fs::exists(dir / p.irFile)) << p.irFile;
    }
    fs::remove_all(dir);
}

TEST(AcousticBakeJob, SecondStartIsRefusedUntilTheFirstIsCollected)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 1);
    JobSystem jobs(JobSystemConfig{ 2 });
    const fs::path dir = freshDir("second_start");

    AcousticBakeJob job;
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
    EXPECT_FALSE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
    const std::shared_ptr<const AcousticBakeResult> first = waitForResult(job, jobs);
    ASSERT_NE(first, nullptr);
    EXPECT_TRUE(first->ok);

    // Collected: a new bake may start, and the unchanged scene is not re-baked.
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
    const std::shared_ptr<const AcousticBakeResult> second = waitForResult(job, jobs);
    ASSERT_NE(second, nullptr);
    EXPECT_TRUE(second->ok);
    EXPECT_TRUE(second->upToDate);
    fs::remove_all(dir);
}

TEST(AcousticBakeJob, CancelBeforeStartLeavesThePreviousBake)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 2);
    const fs::path dir = freshDir("cancel_before_start");
    std::atomic<bool> blockerRunning{ false };
    std::atomic<bool> releaseBlocker{ false };
    {
        JobSystem jobs(JobSystemConfig{ 2 });  // one background job at a time
        ASSERT_EQ(jobs.maxBackgroundInFlight(), 1);
        ASSERT_TRUE(bakeScene(scene, world, jobs, dir.string(), BakeParams{}).ok);
        const std::vector<char> indexBefore = readBytes(dir / "acoustics_index.json");
        const std::vector<std::string> filesBefore = listFiles(dir);
        addPillar(scene, world);  // so the next bake would write

        // Hold the only background slot, so the bake is queued, not running.
        jobs.submitBackground(
            [&]()
            {
                blockerRunning.store(true);
                while (!releaseBlocker.load())
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            });
        while (!blockerRunning.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        AcousticBakeJob job;
        ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
        job.cancel();
        EXPECT_TRUE(job.isActive()) << "a cancelled job is idle before its worker ran";
        releaseBlocker.store(true);

        // Only the worker ends the job: idle again proves it ran to its end.
        ASSERT_TRUE(waitUntilIdle(job, jobs)) << "the cancelled worker never ran";
        EXPECT_EQ(job.takeResult(), nullptr) << "a cancelled job's result was delivered";
        EXPECT_EQ(readBytes(dir / "acoustics_index.json"), indexBefore);
        EXPECT_EQ(listFiles(dir), filesBefore);
    }
    fs::remove_all(dir);
}

TEST(AcousticBakeJob, CancelMidBakeKeepsTheJobUntilItsWorkerEnds)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 4);
    const fs::path dir = freshDir("cancel_mid_bake");
    ProbeGate gate;
    {
        JobSystem jobs(JobSystemConfig{ 2 });
        ASSERT_TRUE(bakeScene(scene, world, jobs, dir.string(), BakeParams{}).ok);
        const std::vector<char> indexBefore = readBytes(dir / "acoustics_index.json");
        const std::vector<std::string> filesBefore = listFiles(dir);
        addPillar(scene, world);

        AcousticBakeJob job;
        ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false, gate.hook()));
        ASSERT_TRUE(gate.waitPaused());
        job.cancel();

        // The cancelled worker is still mid-bake: no second bake may start.
        EXPECT_TRUE(job.isActive());
        const bool secondStarted = job.start(scene, world, jobs, dir.string(), BakeParams{}, false);
        EXPECT_FALSE(secondStarted) << "a second bake started beside the cancelled one";
        gate.released.store(true);
        if (secondStarted)
        {
            waitForResult(job, jobs);
        }

        ASSERT_TRUE(waitUntilIdle(job, jobs));
        EXPECT_EQ(job.takeResult(), nullptr);
        EXPECT_EQ(readBytes(dir / "acoustics_index.json"), indexBefore)
            << "the cancelled bake committed";
        EXPECT_EQ(listFiles(dir), filesBefore) << "the cancelled bake left files behind";

        // Now idle: a new bake starts and commits.
        ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false));
        const std::shared_ptr<const AcousticBakeResult> r = waitForResult(job, jobs);
        ASSERT_NE(r, nullptr);
        EXPECT_TRUE(r->ok);
        EXPECT_FALSE(r->upToDate);
    }
    fs::remove_all(dir);
}

TEST(AcousticBakeJob, DestroyedMidBakeCommitsNothing)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 4);
    const fs::path dir = freshDir("destroyed_mid_bake");
    ProbeGate gate;  // outlives the JobSystem, so the worker's hook stays valid
    {
        JobSystem jobs(JobSystemConfig{ 2 });
        {
            AcousticBakeJob job;
            ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, false, gate.hook()));
            ASSERT_TRUE(gate.waitPaused());
        }  // destroyed mid-bake: detaches without waiting
        gate.released.store(true);
    }  // ~JobSystem waits for the worker
    EXPECT_FALSE(fs::exists(dir / "acoustics_index.json"));
    for (const std::string& name : listFiles(dir))
    {
        ADD_FAILURE() << "left behind: " << name;
    }
    fs::remove_all(dir);
}

TEST(AcousticBaker, BakeSceneCreatesBodiesTheSceneHasNotBuiltYet)
{
    // The --bake-acoustics CLI bakes before the first frame, which is where
    // RigidBody components normally get their Jolt bodies.
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("cli");
    Entity* wall = scene.createEntity("wall");
    auto* rb = wall->addComponent<RigidBody>();
    rb->motionType = BodyMotionType::STATIC;
    rb->shapeSize = glm::vec3(4.0f, 2.5f, 5.0f);
    rb->surfaceMaterial = SurfaceMaterial::Stone;
    Entity* probe = scene.createEntity("probe");
    probe->transform.position = glm::vec3(0.5f, 1.0f, 0.5f);
    probe->addComponent<AcousticProbeComponent>();
    scene.update(0.0f);
    ASSERT_FALSE(rb->hasBody());

    JobSystem jobs(JobSystemConfig{ 0 });
    const fs::path dir = freshDir("cli_bodies");
    const AcousticBakeResult r = bakeScene(scene, world, jobs, dir.string(), BakeParams{});
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.facets.empty()) << "the bake saw no geometry";
    EXPECT_TRUE(rb->hasBody());
    fs::remove_all(dir);
}

TEST(AcousticBaker, BakeBeforeTheFirstFrameMatchesTheEditorsBake)
{
    // A room away from the origin, with the probe under a moved parent: both
    // are wrong while the world positions have not been worked out.
    const auto fill = [](Scene& scene)
    {
        Entity* room = scene.createEntity("room");
        room->transform.position = glm::vec3(20.0f, 3.0f, -15.0f);
        auto* rb = room->addComponent<RigidBody>();
        rb->motionType = BodyMotionType::STATIC;
        rb->shapeSize = glm::vec3(4.0f, 2.5f, 5.0f);
        rb->surfaceMaterial = SurfaceMaterial::Stone;
        auto probe = std::make_unique<Entity>("probe");
        probe->transform.position = glm::vec3(1.0f, -0.5f, 2.0f);
        probe->addComponent<AcousticProbeComponent>();
        room->addChild(std::move(probe));
    };
    JobSystem jobs(JobSystemConfig{ 2 });
    const fs::path cliDir = freshDir("cli_first_frame");
    const fs::path editorDir = freshDir("editor_first_frame");

    PhysicsWorld cliWorld;
    ASSERT_TRUE(cliWorld.initialize());
    Scene cliScene("room");
    fill(cliScene);
    const AcousticBakeResult cli = bakeScene(cliScene, cliWorld, jobs, cliDir.string(), BakeParams{});
    ASSERT_TRUE(cli.ok);

    // The editor's button works on a scene that has been through a frame.
    PhysicsWorld editorWorld;
    ASSERT_TRUE(editorWorld.initialize());
    Scene editorScene("room");
    fill(editorScene);
    editorScene.update(0.0f);
    editorScene.forEachEntity([&](Entity& entity)
    {
        if (auto* rb = entity.getComponent<RigidBody>()) rb->createBody(editorWorld);
    });
    AcousticBakeJob job;
    ASSERT_TRUE(job.start(editorScene, editorWorld, jobs, editorDir.string(), BakeParams{}, false));
    const std::shared_ptr<const AcousticBakeResult> editor = waitForResult(job, jobs);
    ASSERT_NE(editor, nullptr);
    ASSERT_TRUE(editor->ok);

    ASSERT_EQ(cli.probes.size(), 1u);
    ASSERT_EQ(editor->probes.size(), 1u);
    const glm::vec3 expected(21.0f, 2.5f, -13.0f);
    EXPECT_LT(glm::length(cli.probes[0].position - expected), 1e-3f) << "probe misplaced";
    EXPECT_LT(glm::length(editor->probes[0].position - expected), 1e-3f);
    EXPECT_EQ(readBytes(cliDir / cli.probes[0].irFile),
              readBytes(editorDir / editor->probes[0].irFile))
        << "the two bakes of one room sound different";
    fs::remove_all(cliDir);
    fs::remove_all(editorDir);
}

TEST(AcousticBakeJob, UpToDateCheckFlagsChangedSceneAndWritesNothing)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("room");
    buildRoom(scene, world, 2);
    JobSystem jobs(JobSystemConfig{ 2 });
    const fs::path dir = freshDir("check");
    const fs::path index = dir / "acoustics_index.json";

    ASSERT_TRUE(bakeScene(scene, world, jobs, dir.string(), BakeParams{}).ok);
    const fs::file_time_type aged = fs::last_write_time(index) - std::chrono::hours(1);
    fs::last_write_time(index, aged);

    AcousticBakeJob job;
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, true));
    std::shared_ptr<const AcousticBakeResult> r = waitForResult(job, jobs);
    ASSERT_NE(r, nullptr);
    EXPECT_TRUE(r->upToDate) << "a just-baked scene reads as out of date";

    addPillar(scene, world);
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), BakeParams{}, true));
    r = waitForResult(job, jobs);
    ASSERT_NE(r, nullptr);
    EXPECT_FALSE(r->upToDate) << "changed geometry reads as up to date";
    EXPECT_FALSE(r->ok);
    EXPECT_EQ(fs::last_write_time(index), aged) << "the check wrote to the sidecar";

    // Changed bake settings are out of date too.
    BakeParams otherParams;
    otherParams.reflectionOrder = 1;
    const AcousticBakeResult rebaked = bakeScene(scene, world, jobs, dir.string(), BakeParams{});
    ASSERT_TRUE(rebaked.ok);
    ASSERT_TRUE(job.start(scene, world, jobs, dir.string(), otherParams, true));
    r = waitForResult(job, jobs);
    ASSERT_NE(r, nullptr);
    EXPECT_FALSE(r->upToDate);
    fs::remove_all(dir);
}

TEST(ReverbSystemBake, BackgroundBakeNeedsAnInitialisedSystem)
{
    ReverbSystem reverb;  // never initialize()'d
    Scene scene("unsaved");
    EXPECT_FALSE(reverb.startBakeAcoustics(scene));
    EXPECT_FALSE(reverb.isBakingAcoustics());
    EXPECT_EQ(reverb.lastBakeResult(), nullptr);
    EXPECT_FALSE(reverb.bakedAcousticsStale());
}
