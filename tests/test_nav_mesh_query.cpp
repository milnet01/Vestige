// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_nav_mesh_query.cpp
/// @brief Unit tests for NavMeshQuery's partial-result surface.
///
/// Phase 10.9 Slice 3 S8 — `findPath` used to collapse the Detour
/// `DT_PARTIAL_RESULT` flag into an "either full waypoints or empty"
/// return value, so agents silently arrived short of unreachable
/// targets with no hook for AI to notice or replan. The new
/// `findPathWithStatus` surfaces the partial flag via `PathResult`,
/// and a detail helper `isPartialPathStatus` makes the
/// flag-extraction logic independently testable without a live
/// Detour nav mesh.
///
/// Pinned here: the bit-extraction helper, the empty result of an
/// uninitialised query, and paths over a hand-made strip of polygons too long
/// for one query. Baking from a scene is test_nav_mesh_builder.cpp's.

#include <gtest/gtest.h>

#include "nav_ground_helpers.h"
#include "navigation/nav_mesh_query.h"

#include <memory>
#include <vector>

// DT_* status bits, as DetourStatus.h numbers them.
namespace
{
constexpr unsigned int kDtFailure       = 1u << 31;
constexpr unsigned int kDtSuccess       = 1u << 30;
constexpr unsigned int kDtPartialResult = 1u << 6;
constexpr unsigned int kDtOutOfNodes    = 1u << 5;
constexpr unsigned int kDtBufferTooSmall = 1u << 4;
}

using namespace Vestige;
using Vestige::Test::makeStrip;

// =============================================================================
// Phase 10.9 Slice 3 S8 — isPartialPathStatus helper.
//
// The helper exists so the Detour-status-to-bool translation is
// testable without a live nav mesh. Before S8 there was no helper
// and no test — the partial flag was silently discarded at the
// findPath call site.
// =============================================================================

TEST(NavMeshPartialStatus, SuccessWithoutPartialFlagIsNotPartial_S8)
{
    EXPECT_FALSE(detail::isPartialPathStatus(kDtSuccess));
}

TEST(NavMeshPartialStatus, SuccessWithPartialFlagIsPartial_S8)
{
    EXPECT_TRUE(detail::isPartialPathStatus(kDtSuccess | kDtPartialResult))
        << "A successful query that only reached a best-guess polygon must "
           "report partial=true so AI consumers can notice the target was "
           "unreachable instead of silently stopping short.";
}

TEST(NavMeshPartialStatus, FailureWithPartialFlagIsNotPartial_S8)
{
    // DT_FAILURE dominates: a failed query never produces a valid
    // path, so the partial flag on a failed status must not surface
    // as "partial path".
    EXPECT_FALSE(detail::isPartialPathStatus(kDtFailure | kDtPartialResult))
        << "A failed query must not masquerade as a partial path even when "
           "the partial bit is incidentally set — failure means no path at "
           "all, and the returned waypoint list is empty.";
}

TEST(NavMeshPartialStatus, SuccessWithUnrelatedDetailBitsIsNotPartial_S8)
{
    // Out-of-nodes is a separate detail bit; it must not be confused
    // with DT_PARTIAL_RESULT.
    EXPECT_FALSE(detail::isPartialPathStatus(kDtSuccess | kDtOutOfNodes));
}

TEST(NavMeshPartialStatus, BarePartialBitWithoutSuccessIsNotPartial_S8)
{
    // A status with only the partial bit set (no DT_SUCCESS) is not
    // a meaningful success — reject it rather than report partial.
    EXPECT_FALSE(detail::isPartialPathStatus(kDtPartialResult));
}

// =============================================================================
// Phase 10.9 Slice 3 S8 — findPathWithStatus on an uninitialised query.
//
// The legacy `findPath` returned an empty vector when the query was
// not initialised. The new `findPathWithStatus` must honour the
// same contract: empty waypoints + partial=false.
// =============================================================================

TEST(NavMeshQueryWithStatus, UninitialisedQueryReturnsEmptyWaypoints_S8)
{
    NavMeshQuery query;
    ASSERT_FALSE(query.isReady());

    const PathResult result =
        query.findPathWithStatus(glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f));

    EXPECT_TRUE(result.waypoints.empty());
}

TEST(NavMeshQueryWithStatus, UninitialisedQueryReportsNotPartial_S8)
{
    NavMeshQuery query;
    ASSERT_FALSE(query.isReady());

    const PathResult result =
        query.findPathWithStatus(glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f));

    EXPECT_FALSE(result.partial)
        << "An uninitialised query has no nav mesh at all, so the result "
           "is not a partial path — it's no path. Only a Detour success "
           "with DT_PARTIAL_RESULT should set partial=true.";
}

TEST(NavMeshQueryWithStatus, LegacyFindPathStillReturnsEmptyWhenUninitialised_S8)
{
    // Backward-compat: the original `findPath` call site in
    // NavigationSystem must keep working unchanged.
    NavMeshQuery query;
    const std::vector<glm::vec3> waypoints =
        query.findPath(glm::vec3(0.0f), glm::vec3(10.0f, 0.0f, 0.0f));
    EXPECT_TRUE(waypoints.empty());
}

// =============================================================================
// A path too long for one query (C-247)
// =============================================================================

TEST(NavMeshPartialStatus, SuccessWithAFullBufferIsPartial_C247)
{
    EXPECT_TRUE(detail::isPartialPathStatus(kDtSuccess | kDtBufferTooSmall));
    EXPECT_FALSE(detail::isPartialPathStatus(kDtFailure | kDtBufferTooSmall));
}

TEST(NavMeshPartialStatus, EachReasonToStopShortHasItsName_1843)
{
    EXPECT_EQ(detail::pathGapOf(kDtSuccess), PathGap::NONE);
    EXPECT_EQ(detail::pathGapOf(kDtFailure | kDtPartialResult), PathGap::NONE);
    EXPECT_EQ(detail::pathGapOf(kDtSuccess | kDtBufferTooSmall), PathGap::TOO_LONG);
    EXPECT_EQ(detail::pathGapOf(kDtSuccess | kDtPartialResult), PathGap::NO_WAY);
    EXPECT_EQ(detail::pathGapOf(kDtSuccess | kDtPartialResult | kDtBufferTooSmall),
              PathGap::NO_WAY);
    EXPECT_EQ(detail::pathGapOf(kDtSuccess | kDtPartialResult | kDtOutOfNodes), PathGap::GAVE_UP);
}

TEST(NavMeshQueryWithStatus, APathTooLongForOneQueryIsPartial_C247)
{
    const auto strip = makeStrip(400);
    ASSERT_NE(strip, nullptr);
    NavMeshQuery query;
    ASSERT_TRUE(query.initialize(strip.get()));

    const PathResult shortPath =
        query.findPathWithStatus(glm::vec3(0.5f, 0.0f, 2.0f), glm::vec3(100.5f, 0.0f, 2.0f));
    ASSERT_FALSE(shortPath.waypoints.empty());
    EXPECT_NEAR(shortPath.waypoints.back().x, 100.5f, 0.01f);
    EXPECT_FALSE(shortPath.partial);

    const PathResult longPath =
        query.findPathWithStatus(glm::vec3(0.5f, 0.0f, 2.0f), glm::vec3(399.5f, 0.0f, 2.0f));
    ASSERT_FALSE(longPath.waypoints.empty());
    EXPECT_LT(longPath.waypoints.back().x, 300.0f);
    EXPECT_TRUE(longPath.partial) << "it stops short, and must say so";
    EXPECT_EQ(shortPath.gap, PathGap::NONE);
    EXPECT_EQ(longPath.gap, PathGap::TOO_LONG);

    const PathResult cutPath =
        query.findPathWithStatus(glm::vec3(0.5f, 0.0f, 2.0f), glm::vec3(100.5f, 0.0f, 2.0f), 20);
    ASSERT_FALSE(cutPath.waypoints.empty());
    EXPECT_NEAR(cutPath.waypoints.back().x, 20.0f, 0.01f);
    EXPECT_EQ(cutPath.gap, PathGap::TOO_LONG);
}

// A search has room for 2048 polygons. Past that it cannot know.
TEST(NavMeshQueryWithStatus, ASearchThatGaveUpSaysSo_1843)
{
    const auto strip = makeStrip(3000);
    ASSERT_NE(strip, nullptr);
    NavMeshQuery query;
    ASSERT_TRUE(query.initialize(strip.get()));
    const PathResult path =
        query.findPathWithStatus(glm::vec3(0.5f, 0.0f, 2.0f), glm::vec3(2999.5f, 0.0f, 2.0f));
    EXPECT_TRUE(path.partial);
    EXPECT_EQ(path.gap, PathGap::GAVE_UP);
}
