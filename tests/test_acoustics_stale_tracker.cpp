// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_acoustics_stale_tracker.cpp
/// @brief AX3 B5 — when ReverbSystem checks a loaded acoustic bake against its
///        scene, and which results may set or clear its stale flag.

#include "audio/acoustics_stale_tracker.h"

#include <gtest/gtest.h>

#include <string>

using namespace Vestige;

TEST(AcousticsStaleTracker, CheckFindingAMismatchSetsStale)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("a.scene", "a_acoustics", true);
    std::string path;
    ASSERT_TRUE(t.takeCheckToStart(false, true, path));
    EXPECT_EQ(path, "a.scene");
    EXPECT_FALSE(t.takeCheckToStart(false, true, path));  // owed once
    t.onCheckFinished("a.scene", "a.scene", false);
    EXPECT_TRUE(t.isStale());

    t.onBakeLoaded("a.scene", "a_acoustics", true);  // a reload clears it
    EXPECT_FALSE(t.isStale());
}

TEST(AcousticsStaleTracker, NoBakeOwesNoCheck)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("a.scene", "a_acoustics", false);
    std::string path;
    EXPECT_FALSE(t.takeCheckToStart(false, true, path));
}

TEST(AcousticsStaleTracker, CheckWaitsForTheEditorAndForRunningJobs)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("a.scene", "a_acoustics", true);
    std::string path;
    EXPECT_FALSE(t.takeCheckToStart(false, false, path)) << "checked outside the editor";
    EXPECT_FALSE(t.takeCheckToStart(true, true, path)) << "checked while a job ran";
    EXPECT_TRUE(t.isCheckOwed());
    EXPECT_TRUE(t.takeCheckToStart(false, true, path));
    EXPECT_EQ(path, "a.scene");
}

TEST(AcousticsStaleTracker, OwnFreshBakeSkipsTheReloadCheck)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("a.scene", "a_acoustics", true);
    std::string path;
    ASSERT_TRUE(t.takeCheckToStart(false, true, path));
    t.onCheckFinished("a.scene", "a.scene", false);
    ASSERT_TRUE(t.isStale());

    EXPECT_TRUE(t.onBakeFinished("a_acoustics", "a_acoustics", true, false));  // reload
    EXPECT_FALSE(t.isStale());
    t.onBakeLoaded("a.scene", "a_acoustics", true);
    EXPECT_FALSE(t.takeCheckToStart(false, true, path)) << "re-checked our own fresh bake";

    // Only that one reload is exempt.
    t.onBakeLoaded("a.scene", "a_acoustics", true);
    EXPECT_TRUE(t.takeCheckToStart(false, true, path));
}

TEST(AcousticsStaleTracker, ResultsForAnotherSceneChangeNothing)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("b.scene", "b_acoustics", true);
    std::string path;
    ASSERT_TRUE(t.takeCheckToStart(false, true, path));
    t.onCheckFinished("a.scene", "b.scene", false);  // a check made for a.scene
    EXPECT_FALSE(t.isStale());

    t.onCheckFinished("b.scene", "b.scene", false);
    ASSERT_TRUE(t.isStale());
    // A bake of a.scene's sidecar says nothing about b.scene.
    EXPECT_FALSE(t.onBakeFinished("a_acoustics", "b_acoustics", true, false));
    EXPECT_TRUE(t.isStale());
    // Nor does a failed bake of b.scene.
    EXPECT_FALSE(t.onBakeFinished("b_acoustics", "b_acoustics", false, false));
    EXPECT_TRUE(t.isStale());
}

TEST(AcousticsStaleTracker, SceneLoadedDuringABakeIsCheckedAfterIt)
{
    AcousticsStaleTracker t;
    t.onBakeLoaded("b.scene", "b_acoustics", true);  // loaded while a.scene bakes
    std::string path;
    EXPECT_FALSE(t.takeCheckToStart(true, true, path));
    EXPECT_FALSE(t.onBakeFinished("a_acoustics", "b_acoustics", true, false));
    EXPECT_TRUE(t.takeCheckToStart(false, true, path));
    EXPECT_EQ(path, "b.scene");
}

TEST(AcousticsStaleTracker, InterruptedCheckIsOwedUnlessTheBakeAnswersIt)
{
    AcousticsStaleTracker t;
    std::string path;
    t.onCheckInterrupted("a.scene", "a_acoustics");
    EXPECT_FALSE(t.onBakeFinished("a_acoustics", "a_acoustics", false, false));  // failed
    EXPECT_TRUE(t.takeCheckToStart(false, true, path));

    t.onCheckInterrupted("a.scene", "a_acoustics");
    EXPECT_FALSE(t.onBakeFinished("a_acoustics", "a_acoustics", true, true));  // up to date
    EXPECT_FALSE(t.takeCheckToStart(false, true, path)) << "the bake already answered it";
}
