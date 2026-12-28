// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_fixed_surface.cpp
/// @brief 3D_E-1806: a crate slides and lands the same on every fixed surface
///        that sets no grip or bounce of its own: a RigidBody, a plain mesh's
///        box, the terrain and the ground plane.
#include "core/engine.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "physics/static_collider_bodies.h"
#include "physics/terrain_height_field.h"
#include "scene/entity.h"
#include "scene/scene_manager.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <vector>

using namespace Vestige;

namespace
{

constexpr float DT = 1.0f / 60.0f;
constexpr float CRATE_HALF = 0.25f;

/// A fixed surface with its top at height 0, laid by @a lay.
struct FixedSurface
{
    const char* name;
    std::function<void(Engine&, Entity&, StaticColliderBodies&)> lay;
};

std::vector<FixedSurface> surfaces()
{
    return {
        {"fixed body", [](Engine& engine, Entity& floor, StaticColliderBodies&)
         {
             floor.transform.position = glm::vec3(0.0f, -0.5f, 0.0f);
             floor.update(0.0f);
             auto* body = floor.addComponent<RigidBody>();
             body->shapeSize = glm::vec3(15.0f, 0.5f, 15.0f);
             body->createBody(engine.getPhysicsWorld());
         }},
        {"plain mesh", [](Engine& engine, Entity&, StaticColliderBodies& boxes)
         {
             boxes.rebuild(engine.getPhysicsWorld(), {AABB{glm::vec3(-15.0f, -1.0f, -15.0f),
                                                           glm::vec3(15.0f, 0.0f, 15.0f)}});
         }},
        {"terrain", [](Engine& engine, Entity&, StaticColliderBodies&)
         {
             TerrainHeightFieldDesc desc;
             desc.sampleCount = 33;
             desc.origin = glm::vec3(-16.0f, 0.0f, -16.0f);
             desc.heightScale = 50.0f;
             desc.heights01.resize(33u * 33u, 0.0f);
             const JPH::ShapeRefC shape = createTerrainHeightFieldShape(desc);
             ASSERT_NE(shape, nullptr);
             engine.getPhysicsWorld().createStaticBody(shape.GetPtr(), glm::vec3(0.0f));
         }},
        {"ground plane", [](Engine& engine, Entity&, StaticColliderBodies&)
         {
             engine.getSceneManager().createScene("Empty");
             engine.getSceneManager().setActiveScene("Empty");
             engine.createPhysicsStaticBodies();
         }},
    };
}

struct CrateRun
{
    float slid = 0.0f;      ///< How far a push of 4 m/s took it.
    float rebound = 0.0f;   ///< How high it hopped after a drop of 2 m.
};

CrateRun runCrate(const FixedSurface& surface)
{
    CrateRun out;
    Engine engine;
    PhysicsWorld& world = engine.getPhysicsWorld();
    EXPECT_TRUE(world.initialize());
    {
        Entity floor("Floor");
        StaticColliderBodies boxes;
        surface.lay(engine, floor, boxes);
        const auto addCrate = [&world](const glm::vec3& position)
        {
            return world.createDynamicBody(
                new JPH::BoxShape(JPH::Vec3(CRATE_HALF, CRATE_HALF, CRATE_HALF)), position,
                glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 10.0f, 0.5f, 0.0f);  // set not to bounce
        };

        const JPH::BodyID pushed = addCrate({-5.0f, CRATE_HALF, 0.0f});
        world.getBodyInterface().SetLinearVelocity(pushed, JPH::Vec3(4.0f, 0.0f, 0.0f));
        const JPH::BodyID dropped = addCrate({5.0f, CRATE_HALF + 2.0f, 5.0f});
        bool landed = false;
        for (int i = 0; i < 300; ++i)
        {
            world.update(DT);
            const float height = world.getBodyPosition(dropped).y - CRATE_HALF;
            landed = landed || height < 0.05f;
            out.rebound = landed ? std::max(out.rebound, height) : 0.0f;
        }
        EXPECT_TRUE(landed) << surface.name;
        out.slid = world.getBodyPosition(pushed).x + 5.0f;
        boxes.clear(world);
        if (auto* body = floor.getComponent<RigidBody>())
        {
            body->destroyBody();
        }
    }
    world.shutdown();
    return out;
}

} // namespace

TEST(FixedSurface, ACrateBehavesTheSameOnEveryKind)
{
    // Speed squared over 2 g and a grip of 0.5.
    const float expectedSlide = 4.0f * 4.0f / (2.0f * 9.81f * 0.5f);
    for (const FixedSurface& surface : surfaces())
    {
        const CrateRun crate = runCrate(surface);
        EXPECT_NEAR(crate.slid, expectedSlide, 0.1f * expectedSlide) << surface.name;
        EXPECT_LT(crate.rebound, 0.05f) << surface.name << ": a crate set not to bounce hopped";
    }
}

// The bounce left unset follows the motion type: only a dynamic body has some,
// the same as PhysicsWorld::createDynamicBody gives.
TEST(FixedSurface, ABodyWithNoBounceOfItsOwnBouncesOnlyWhenDynamic)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    {
        const JPH::BodyID plain = world.createDynamicBody(
            new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f)), glm::vec3(0.0f, 5.0f, 0.0f));
        const float ofDynamic = world.getBodyInterface().GetRestitution(plain);
        EXPECT_FLOAT_EQ(ofDynamic, 0.3f);
        for (const BodyMotionType motion :
             {BodyMotionType::STATIC, BodyMotionType::DYNAMIC, BodyMotionType::KINEMATIC})
        {
            Entity entity("Box");
            auto* body = entity.addComponent<RigidBody>();
            body->motionType = motion;
            body->createBody(world);
            EXPECT_FLOAT_EQ(world.getBodyInterface().GetRestitution(body->getBodyId()),
                            motion == BodyMotionType::DYNAMIC ? ofDynamic : 0.0f)
                << static_cast<int>(motion);
            body->destroyBody();
        }
    }
    world.shutdown();
}
