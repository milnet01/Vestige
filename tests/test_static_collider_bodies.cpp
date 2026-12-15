// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_static_collider_bodies.cpp
/// @brief Jolt's static boxes follow the scene's colliders (3D_E-0796).

#include <gtest/gtest.h>

#include <limits>

#include "physics/physics_world.h"
#include "physics/static_collider_bodies.h"

#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

using namespace Vestige;

namespace
{
AABB box(float x)
{
    return AABB::fromCenterSize(glm::vec3(x, 1.0f, 0.0f), glm::vec3(1.0f));
}

unsigned bodyCount(const PhysicsWorld& world)
{
    return world.getSystem()->GetNumBodies();
}
} // namespace

TEST(StaticColliderBodies, HashChangesOnEveryKindOfEdit)
{
    const std::vector<AABB> scene = {box(0.0f), box(5.0f)};
    EXPECT_EQ(hashColliders(scene), hashColliders({box(0.0f), box(5.0f)}));
    EXPECT_NE(hashColliders(scene), hashColliders({box(0.0f), box(5.0f), box(9.0f)}));  // add
    EXPECT_NE(hashColliders(scene), hashColliders({box(0.0f)}));                          // delete
    EXPECT_NE(hashColliders(scene), hashColliders({box(0.0f), box(5.5f)}));               // move
    EXPECT_NE(hashColliders(scene), hashColliders({}));                                   // new empty scene
}

TEST(StaticColliderBodies, HashChangesWhenABoxIsRetagged)
{
    const std::vector<AABB> scene = {box(0.0f), box(5.0f)};
    const std::vector<BodyTag> tags = {{7, SurfaceMaterial::Stone}, {9, SurfaceMaterial::Wood}};
    EXPECT_EQ(hashColliders(scene, tags), hashColliders(scene, tags));
    EXPECT_NE(hashColliders(scene, tags),
              hashColliders(scene, {{7, SurfaceMaterial::Metal}, {9, SurfaceMaterial::Wood}}));
    EXPECT_NE(hashColliders(scene, tags),
              hashColliders(scene, {{7, SurfaceMaterial::Stone}, {8, SurfaceMaterial::Wood}}));
}

// 3D_E-1081: each box carries its entity and what it is made of, so
// footsteps, impacts and sound occlusion stop reading Default everywhere.
TEST(StaticColliderBodies, BodiesCarryTheirEntityAndMaterial)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    StaticColliderBodies statics;

    statics.rebuild(world, {box(0.0f), box(5.0f), box(9.0f)},
                    {{7, SurfaceMaterial::Stone}, {9, SurfaceMaterial::Wood}});
    ASSERT_EQ(statics.bodies().size(), 3u);
    EXPECT_EQ(world.getSurfaceMaterial(statics.bodies()[0]), SurfaceMaterial::Stone);
    EXPECT_EQ(world.getBodyEntity(statics.bodies()[0]), 7u);
    EXPECT_EQ(world.getSurfaceMaterial(statics.bodies()[1]), SurfaceMaterial::Wood);
    EXPECT_EQ(world.getBodyEntity(statics.bodies()[1]), 9u);
    // Past the end of the tags: untagged.
    EXPECT_EQ(world.getSurfaceMaterial(statics.bodies()[2]), SurfaceMaterial::Default);
    EXPECT_EQ(world.getBodyEntity(statics.bodies()[2]), 0u);

    // A new material, once it settles, reaches the body.
    const std::vector<AABB> boxes = {box(0.0f), box(5.0f), box(9.0f)};
    const std::vector<BodyTag> metal = {{7, SurfaceMaterial::Metal}, {9, SurfaceMaterial::Wood}};
    EXPECT_FALSE(statics.update(world, boxes, metal));
    EXPECT_TRUE(statics.update(world, boxes, metal));
    EXPECT_EQ(world.getSurfaceMaterial(statics.bodies()[0]), SurfaceMaterial::Metal);

    statics.clear(world);
    world.shutdown();
}

TEST(StaticColliderBodies, BoxesFollowAnEditOnceItSettles)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    StaticColliderBodies statics;

    statics.rebuild(world, {box(0.0f), box(5.0f)});
    ASSERT_EQ(statics.bodies().size(), 2u);
    EXPECT_EQ(bodyCount(world), 2u);

    // Nothing changed: no rebuild.
    EXPECT_FALSE(statics.update(world, {box(0.0f), box(5.0f)}));

    // A prop is dragged over two frames, then let go: one rebuild, after it settles.
    EXPECT_FALSE(statics.update(world, {box(0.0f), box(6.0f)}));
    EXPECT_FALSE(statics.update(world, {box(0.0f), box(7.0f)}));
    EXPECT_TRUE(statics.update(world, {box(0.0f), box(7.0f)}));
    ASSERT_EQ(statics.bodies().size(), 2u);
    EXPECT_NEAR(world.getBodyPosition(statics.bodies()[1]).x, 7.0f, 0.001f);
    EXPECT_EQ(bodyCount(world), 2u) << "the old boxes must be removed, not kept";

    // A prop is deleted.
    EXPECT_FALSE(statics.update(world, {box(0.0f)}));
    EXPECT_TRUE(statics.update(world, {box(0.0f)}));
    EXPECT_EQ(bodyCount(world), 1u);

    // Another scene is opened, with no blocking props at all.
    EXPECT_FALSE(statics.update(world, {}));
    EXPECT_TRUE(statics.update(world, {}));
    EXPECT_EQ(bodyCount(world), 0u);

    world.shutdown();
}

namespace
{
/// World height where a ray cast straight down from (x, 1, z) first hits, or
/// NaN when it hits nothing.
float hitHeightBelow(const PhysicsWorld& world, float x, float z)
{
    const JPH::RRayCast ray{JPH::RVec3(x, 1.0f, z), JPH::Vec3(0.0f, -2.0f, 0.0f)};
    JPH::RayCastResult hit;
    if (!world.getSystem()->GetNarrowPhaseQuery().CastRay(ray, hit))
    {
        return std::numeric_limits<float>::quiet_NaN();
    }
    return 1.0f - 2.0f * hit.mFraction;
}
} // namespace

// 3D_E-1120: a panel, fence or sign under 10 cm thick still gets a box, at
// its real thickness, so the walker cannot pass through it.
TEST(StaticColliderBodies, ThinBoxesStillBlock)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    StaticColliderBodies statics;

    const AABB panel = AABB::fromCenterSize(glm::vec3(0.0f), glm::vec3(2.0f, 0.05f, 2.0f));
    const AABB sheet = AABB::fromCenterSize(glm::vec3(10.0f, 0.0f, 0.0f),
                                            glm::vec3(2.0f, 0.0f, 2.0f));  // no thickness at all
    statics.rebuild(world, {panel, sheet, box(3.0f)});
    EXPECT_EQ(statics.bodies().size(), 3u);

    EXPECT_NEAR(hitHeightBelow(world, 0.0f, 0.0f), 0.025f, 0.002f)
        << "the panel's top face, not a box swollen to Jolt's convex radius";
    EXPECT_NEAR(hitHeightBelow(world, 10.0f, 0.0f), 0.0f, 0.001f);

    statics.clear(world);
    world.shutdown();
}

// A box with no thickness at all still holds up what lands on it.
TEST(StaticColliderBodies, AFlatSheetHoldsUpWhatFallsOnIt)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    StaticColliderBodies statics;

    statics.rebuild(world, {AABB::fromCenterSize(glm::vec3(0.0f), glm::vec3(4.0f, 0.0f, 4.0f))});
    const JPH::BodyID ball =
        world.createDynamicBody(new JPH::SphereShape(0.2f), glm::vec3(0.3f, 1.0f, 0.2f));
    for (int i = 0; i < 120; ++i)
    {
        world.update(1.0f / 60.0f);
    }
    EXPECT_NEAR(world.getBodyPosition(ball).y, 0.2f, 0.01f) << "the ball fell through the sheet";

    world.destroyBody(ball);
    statics.clear(world);
    world.shutdown();
}

namespace
{
/// Rebuilds from {bad, a good box}, tagged 1 and 2, and checks only the good
/// box got a body, with its own tag.
void expectOnlyTheGoodBox(const AABB& bad)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    StaticColliderBodies statics;

    statics.rebuild(world, {bad, box(5.0f)},
                    {{1, SurfaceMaterial::Glass}, {2, SurfaceMaterial::Wood}});

    EXPECT_EQ(bodyCount(world), 1u);
    if (statics.bodies().size() == 1u)
    {
        EXPECT_EQ(world.getBodyEntity(statics.bodies()[0]), 2u);
        EXPECT_EQ(world.getSurfaceMaterial(statics.bodies()[0]), SurfaceMaterial::Wood);
    }
    else
    {
        ADD_FAILURE() << statics.bodies().size() << " bodies built, want 1";
    }

    statics.clear(world);
    world.shutdown();
}
} // namespace

// An inside-out box (min above max) is not a collider: no body for it.
TEST(StaticColliderBodies, InsideOutBoxBuildsNoBody)
{
    expectOnlyTheGoodBox(AABB{glm::vec3(1.0f), glm::vec3(-1.0f)});
}

// Nor is a box with a non-finite corner.
TEST(StaticColliderBodies, NonFiniteBoxBuildsNoBody)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    expectOnlyTheGoodBox(AABB{glm::vec3(0.0f), glm::vec3(nan, 1.0f, 1.0f)});
}

// C-250: past the world's body limit Jolt hands back an invalid BodyID, which
// was kept and counted as a box. Refused boxes are now left out and counted.
TEST(StaticColliderBodies, BoxesPastTheBodyLimitAreCountedNotKept)
{
    PhysicsWorldConfig config;
    config.maxBodies = 2;
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize(config));

    StaticColliderBodies bodies;
    bodies.rebuild(world, {box(0.0f), box(3.0f), box(6.0f)});

    EXPECT_EQ(bodies.bodies().size(), 2u);
    for (const JPH::BodyID id : bodies.bodies())
    {
        EXPECT_FALSE(id.IsInvalid());
    }
    EXPECT_EQ(bodies.failedCount(), 1u);

    world.shutdown();
}
