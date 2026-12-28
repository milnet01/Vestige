// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_dismemberment.cpp
/// @brief Dismemberment mesh splitting and zone damage (review 2026-12-03
/// batch 10: C-236, C-237, C-466).

#include "physics/dismemberment.h"
#include "physics/dismemberment_zones.h"
#include "animation/skeleton.h"

#include <gtest/gtest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace Vestige;

namespace
{

// Joint 0 "Body" (root) and joint 1 "Arm" (child of the body).
Skeleton makeArmSkeleton()
{
    Skeleton skeleton;
    Joint body;
    body.name = "Body";
    Joint arm;
    arm.name = "Arm";
    arm.parentIndex = 0;
    skeleton.m_joints = {body, arm};
    skeleton.m_rootJoints = {0};
    skeleton.buildUpdateOrder();
    return skeleton;
}

// A triangular tube along x from -1 to +1 with a ring of three vertices
// every 0.5. Rings at x <= armFromX are skinned to the body, the rest to the
// arm; by default the weights change between the rings at 0 and 0.5.
void makeTube(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices,
              float armFromX = 0.0f)
{
    const glm::vec2 ring[3] = {{0.0f, 1.0f}, {-0.866f, -0.5f}, {0.866f, -0.5f}};
    const float ringX[5] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
    vertices.clear();
    for (float x : ringX)
    {
        for (const glm::vec2& r : ring)
        {
            Vertex v{};
            v.position = glm::vec3(x, r.x, r.y);
            v.normal = glm::normalize(glm::vec3(0.0f, r.x, r.y));
            v.boneIds = glm::ivec4(x > armFromX ? 1 : 0, 0, 0, 0);
            v.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
            vertices.push_back(v);
        }
    }
    indices.clear();
    for (uint32_t segment = 0; segment < 4; ++segment)
    {
        const uint32_t base = segment * 3;
        for (uint32_t i = 0; i < 3; ++i)
        {
            const uint32_t j = (i + 1) % 3;
            indices.insert(indices.end(),
                {base + i, base + j, base + j + 3, base + i, base + j + 3, base + i + 3});
        }
    }
}

float surfaceArea(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices)
{
    float area = 0.0f;
    for (size_t t = 0; t + 2 < indices.size(); t += 3)
    {
        const glm::vec3& a = vertices[indices[t]].position;
        const glm::vec3& b = vertices[indices[t + 1]].position;
        const glm::vec3& c = vertices[indices[t + 2]].position;
        area += 0.5f * glm::length(glm::cross(b - a, c - a));
    }
    return area;
}

// Checks a split of the tube at x = cutX: each half on its own side of the
// cut, the side's area split in proportion, and the cap ring at the cut and
// on the edge of both halves.
void expectTubeCutAt(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices,
                     const SplitResult& result, float cutX)
{
    ASSERT_TRUE(result.success);
    for (const Vertex& v : result.bodyVertices)
    {
        EXPECT_LE(v.position.x, cutX + 1e-4f) << "the body keeps a piece of the arm";
    }
    for (const Vertex& v : result.limbVertices)
    {
        EXPECT_GE(v.position.x, cutX - 1e-4f) << "the arm keeps a piece of the body";
    }

    const float fullArea = surfaceArea(vertices, indices);
    EXPECT_NEAR(surfaceArea(result.bodyVertices, result.bodyIndices),
                fullArea * (cutX + 1.0f) / 2.0f, 1e-3f);
    EXPECT_NEAR(surfaceArea(result.limbVertices, result.limbIndices),
                fullArea * (1.0f - cutX) / 2.0f, 1e-3f);

    ASSERT_GE(result.capVertices.size(), 4u);  // centre plus the ring
    for (size_t c = 0; c < result.capVertices.size(); ++c)
    {
        const glm::vec3& p = result.capVertices[c].position;
        EXPECT_NEAR(p.x, cutX, 1e-4f) << "cap vertex " << c << " is not at the cut";
        if (c == 0)
        {
            continue;  // the centre is on neither half's edge
        }
        auto has = [&](const std::vector<Vertex>& side)
        {
            for (const Vertex& v : side)
            {
                if (glm::distance(v.position, p) < 1e-4f)
                {
                    return true;
                }
            }
            return false;
        };
        EXPECT_TRUE(has(result.bodyVertices)) << "cap corner " << c << " is not on the body's edge";
        EXPECT_TRUE(has(result.limbVertices)) << "cap corner " << c << " is not on the arm's edge";
    }
}

} // namespace

// C-236: a triangle crossing the cut went whole to one side, so each side
// kept pieces of the other and the cap did not meet the cut edge. Both halves
// are now emitted, split where the edges cross the plane.
TEST(DismembermentSplit, StraddlingTrianglesAreCutAtThePlane_C236)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);

    // Cut at x = 0.25, between the rings where the weights change.
    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    std::vector<glm::mat4> joints(2, glm::mat4(1.0f));

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    expectTubeCutAt(vertices, indices, result, 0.25f);
}

// C-237: cutPlaneOffset was never applied, so the cut always sat at the
// joint. It moves the cut along the bone axis (the cut normal), in joint
// space; and the plane, not the weights, decides which side of it an arm
// vertex is on, so the cut can cross the arm away from where the weights
// change (review lane, 2026-12-17: the cap collapsed onto the weight ring).
TEST(DismembermentSplit, CutPlaneOffsetMovesTheCut_C237)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.65f;
    // The arm joint sits at x = 0.1, so the cut is at x = 0.75, between the
    // rings at 0.5 and 1 (the weights change between 0 and 0.5).
    std::vector<glm::mat4> joints = {
        glm::mat4(1.0f), glm::translate(glm::mat4(1.0f), glm::vec3(0.1f, 0.0f, 0.0f))};

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    expectTubeCutAt(vertices, indices, result, 0.75f);
}

// C-466: NaN damage left health NaN (never severed); negative damage healed
// past maxHealth. Both are ignored. Infinite damage is a valid kill.
TEST(DismembermentZonesDamage, NonFiniteOrNegativeDamageIsIgnored_C466)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.health = 100.0f;
    zone.maxHealth = 100.0f;
    const int index = zones.addZone(zone);

    EXPECT_FALSE(zones.applyDamage(index, std::numeric_limits<float>::quiet_NaN()));
    EXPECT_FALSE(zones.applyDamage(index, -50.0f));
    EXPECT_FALSE(zones.applyDamage(index, -std::numeric_limits<float>::infinity()));
    EXPECT_FLOAT_EQ(zones.getZone(index).health, 100.0f);
    EXPECT_FLOAT_EQ(zones.getZone(index).damageVisualScale, 0.0f);

    EXPECT_TRUE(zones.applyDamage(index, 100.0f)) << "a NaN earlier left the zone unseverable";
    EXPECT_TRUE(zones.isZoneSevered(index));
}

TEST(DismembermentZonesDamage, InfiniteDamageSevers)
{
    DismembermentZones zones;
    DismembermentZone zone;
    zone.health = 100.0f;
    zone.maxHealth = 100.0f;
    const int index = zones.addZone(zone);

    EXPECT_TRUE(zones.applyDamage(index, std::numeric_limits<float>::infinity()));
    EXPECT_TRUE(zones.isZoneSevered(index));
    EXPECT_FLOAT_EQ(zones.getZone(index).health, 0.0f);
}

// Second review lane 2026-12-17 (D1): a cut at or before the weight boundary
// left body-skinned vertices past the plane on the body, so edges crossing the
// plane had both ends on one side and the cut snapped to a ring. Here the
// weights change between 0.5 and 1 and the cut is at the joint (x = 0.25):
// the body-skinned ring at 0.5, joined to the arm past the plane, goes with
// the arm.
TEST(DismembermentSplit, CutBeforeTheWeightBoundary_D1)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices, 0.5f);

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    std::vector<glm::mat4> joints = {
        glm::mat4(1.0f), glm::translate(glm::mat4(1.0f), glm::vec3(0.25f, 0.0f, 0.0f))};

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    expectTubeCutAt(vertices, indices, result, 0.25f);
    for (size_t t = 0; t + 2 < result.bodyIndices.size(); t += 3)
    {
        const glm::vec3& a = result.bodyVertices[result.bodyIndices[t]].position;
        const glm::vec3& b = result.bodyVertices[result.bodyIndices[t + 1]].position;
        const glm::vec3& c = result.bodyVertices[result.bodyIndices[t + 2]].position;
        EXPECT_GT(glm::length(glm::cross(b - a, c - a)), 1e-6f) << "a zero-area body triangle";
    }
}

// The plane takes body-skinned vertices only where they join the arm past
// the cut: a separate body part past the plane stays with the body.
TEST(DismembermentSplit, BodyPartsAwayFromTheArmStayWithTheBody_D1)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);
    const uint32_t first = static_cast<uint32_t>(vertices.size());
    for (const glm::vec3& p : {glm::vec3(0.8f, 5.0f, 0.0f), glm::vec3(0.9f, 5.0f, 0.0f),
                               glm::vec3(0.85f, 5.1f, 0.0f)})
    {
        Vertex v{};
        v.position = p;
        v.boneIds = glm::ivec4(0);
        v.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        vertices.push_back(v);
    }
    indices.insert(indices.end(), {first, first + 1, first + 2});

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    std::vector<glm::mat4> joints(2, glm::mat4(1.0f));

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    int farOnBody = 0;
    for (const Vertex& v : result.bodyVertices)
    {
        farOnBody += v.position.y > 4.0f ? 1 : 0;
    }
    EXPECT_EQ(farOnBody, 3);
}

// D3 (predates batch 10): cap vertices had no bone weights, so a skinned cap
// collapsed onto bone 0 at weight 0. The body's cap follows the cut joint's
// parent.
TEST(DismembermentSplit, BodyCapIsSkinnedToTheParentJoint_D3)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    std::vector<glm::mat4> joints(2, glm::mat4(1.0f));

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    ASSERT_FALSE(result.capVertices.empty());
    for (const Vertex& v : result.capVertices)
    {
        EXPECT_EQ(v.boneIds.x, 0);
        EXPECT_FLOAT_EQ(v.boneWeights.x, 1.0f) << "a body cap vertex follows no bone";
    }
}

// The stump and its cap kept the severed arm's weights where the skin follows
// the arm before the cut, so moving that joint afterwards dragged them along.
TEST(DismembermentSplit, TheStumpNoLongerFollowsTheSeveredJoint_1417)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices, -0.25f);  // the arm's from the ring at x = 0 on
    for (Vertex& v : vertices)
    {
        if (v.position.x == 0.0f)
        {
            v.boneIds = glm::ivec4(0, 1, 0, 0);
            v.boneWeights = glm::vec4(0.25f, 0.75f, 0.0f, 0.0f);
        }
    }
    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    const std::vector<glm::mat4> joints(2, glm::mat4(1.0f));
    const SplitResult result =
        Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    ASSERT_TRUE(result.success);

    const glm::mat4 skin[2] = {glm::mat4(1.0f),
                               glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f))};
    for (const std::vector<Vertex>* part : {&result.bodyVertices, &result.capVertices})
    {
        ASSERT_FALSE(part->empty());
        for (const Vertex& v : *part)
        {
            glm::vec3 drawn(0.0f);
            for (int i = 0; i < 4; ++i)
            {
                drawn += v.boneWeights[i] * glm::vec3(skin[v.boneIds[i]] * glm::vec4(v.position, 1.0f));
            }
            EXPECT_LT(glm::length(drawn - v.position), 1e-4f) << "at x = " << v.position.x;
        }
    }
}

// The plane under a shoulder passes through the chest too. Where the chest's
// skin joins the arm's past the cut, all of the chest below it came along.
TEST(DismembermentSplit, TheChestStaysWithTheBody)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);
    static constexpr float CHEST_SIDE = 4.0f;  // the arm's radius is 1
    const auto chest = static_cast<uint32_t>(vertices.size());
    for (const float x : {0.6f, 1.0f})
    {
        Vertex v = vertices[0];  // skinned to the body
        v.position = glm::vec3(x, CHEST_SIDE, 0.0f);
        vertices.push_back(v);
    }
    const uint32_t armpit = 9;  // in the ring at x = 0.5
    indices.insert(indices.end(), {armpit, chest, chest + 1});

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    const std::vector<glm::mat4> joints(2, glm::mat4(1.0f));
    const SplitResult result =
        Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    ASSERT_TRUE(result.success);
    const auto isChest = [](const Vertex& v) { return v.position.y == CHEST_SIDE; };
    EXPECT_EQ(std::count_if(result.limbVertices.begin(), result.limbVertices.end(), isChest), 0);
    EXPECT_GE(std::count_if(result.bodyVertices.begin(), result.bodyVertices.end(), isChest), 2);
}

// 3D_E-1604: a mesh shaded flat shares no vertex between its triangles. The cut
// lies before the weight boundary, so the skin between the two must be found by
// going from triangle to triangle.
TEST(DismembermentSplit, AMeshThatSharesNoVerticesIsCutAsCleanly_1604)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> shared;
    std::vector<uint32_t> sharedIndices;
    makeTube(shared, sharedIndices, 0.5f);
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    for (const uint32_t index : sharedIndices)
    {
        indices.push_back(static_cast<uint32_t>(vertices.size()));
        vertices.push_back(shared[index]);
    }

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = -0.25f;
    const std::vector<glm::mat4> joints(2, glm::mat4(1.0f));
    expectTubeCutAt(vertices, indices,
                    Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints), -0.25f);
}

// D3: only the body got a cap, so the severed limb's cut end was open. The
// limb's cap faces the other way and follows the severed bone.
TEST(DismembermentSplit, LimbGetsItsOwnCapFacingBack_D3)
{
    Skeleton skeleton = makeArmSkeleton();
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    makeTube(vertices, indices);

    DismembermentZone zone;
    zone.boneIndex = 1;
    zone.cutPlaneNormal = glm::vec3(1.0f, 0.0f, 0.0f);
    zone.cutPlaneOffset = 0.25f;
    std::vector<glm::mat4> joints(2, glm::mat4(1.0f));

    SplitResult result = Dismemberment::splitAtBone(vertices, indices, zone, skeleton, joints);
    ASSERT_GE(result.limbCapVertices.size(), 4u);
    for (const Vertex& v : result.limbCapVertices)
    {
        EXPECT_NEAR(v.position.x, 0.25f, 1e-4f);
        EXPECT_EQ(v.boneIds.x, 1);
        EXPECT_FLOAT_EQ(v.boneWeights.x, 1.0f);
    }
    auto facing = [](const std::vector<Vertex>& verts, const std::vector<uint32_t>& idx)
    {
        glm::vec3 sum(0.0f);
        for (size_t t = 0; t + 2 < idx.size(); t += 3)
        {
            sum += glm::cross(verts[idx[t + 1]].position - verts[idx[t]].position,
                              verts[idx[t + 2]].position - verts[idx[t]].position);
        }
        return sum;
    };
    EXPECT_GT(facing(result.capVertices, result.capIndices).x, 0.0f) << "the body cap faces into the body";
    EXPECT_LT(facing(result.limbCapVertices, result.limbCapIndices).x, 0.0f) << "the limb cap faces into the limb";
    for (const Vertex& v : result.limbCapVertices)
    {
        EXPECT_EQ(v.color, glm::vec3(1.0f)) << "the cap tints its material";
        EXPECT_NEAR(glm::length(v.tangent), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::length(v.bitangent), 1.0f, 1e-4f);
    }
}
