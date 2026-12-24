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

#include "navigation/nav_mesh_builder.h"
#include "navigation/nav_mesh_query.h"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>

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

/// A straight strip of @a length square polygons, 1 m along X and 4 m wide.
static std::unique_ptr<dtNavMesh, NavMeshDeleter> makeStrip(int length)
{
    constexpr int VERTS_PER_POLY = 4;
    constexpr unsigned short NO_NEIGHBOUR = 0xffff;
    std::vector<unsigned short> verts;
    for (int x = 0; x <= length; ++x)
    {
        const auto column = static_cast<unsigned short>(x);
        verts.insert(verts.end(), {column, 0, 0, column, 0, 4});
    }
    std::vector<unsigned short> polys;
    for (int i = 0; i < length; ++i)
    {
        const auto first = static_cast<unsigned short>(2 * i);
        const auto at = [first](int offset) { return static_cast<unsigned short>(first + offset); };
        const auto before = i > 0 ? static_cast<unsigned short>(i - 1) : NO_NEIGHBOUR;
        const auto after = i + 1 < length ? static_cast<unsigned short>(i + 1) : NO_NEIGHBOUR;
        polys.insert(polys.end(), {at(0), at(1), at(3), at(2),
                                   before, NO_NEIGHBOUR, after, NO_NEIGHBOUR});
    }
    std::vector<unsigned char> areas(static_cast<size_t>(length), 0);
    std::vector<unsigned short> flags(static_cast<size_t>(length), 1);

    dtNavMeshCreateParams params = {};
    params.verts = verts.data();
    params.vertCount = static_cast<int>(verts.size() / 3);
    params.polys = polys.data();
    params.polyAreas = areas.data();
    params.polyFlags = flags.data();
    params.polyCount = length;
    params.nvp = VERTS_PER_POLY;
    params.walkableHeight = 1.8f;
    params.walkableRadius = 0.4f;
    params.walkableClimb = 0.4f;
    params.bmax[0] = static_cast<float>(length);
    params.bmax[1] = 1.0f;
    params.bmax[2] = 4.0f;
    params.cs = 1.0f;
    params.ch = 1.0f;
    params.buildBvTree = true;

    unsigned char* data = nullptr;
    int size = 0;
    std::unique_ptr<dtNavMesh, NavMeshDeleter> mesh(dtAllocNavMesh());
    if (!dtCreateNavMeshData(&params, &data, &size) || !initNavMeshTakingData(*mesh, data, size))
    {
        return nullptr;
    }
    return mesh;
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
}
