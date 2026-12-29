// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_rigid_body.cpp
/// @brief Unit tests for the RigidBody component.
#include "physics/rigid_body.h"
#include "physics/physics_world.h"
#include "physics/jolt_helpers.h"
#include "scene/entity.h"
#include "core/logger.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Basic creation
// ---------------------------------------------------------------------------

TEST(RigidBody, DefaultState)
{
    RigidBody rb;
    EXPECT_EQ(rb.motionType, BodyMotionType::STATIC);
    EXPECT_EQ(rb.shapeType, CollisionShapeType::BOX);
    EXPECT_FALSE(rb.hasBody());
}

TEST(RigidBody, CreateStaticBoxBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("TestBox");
    entity.transform.position = glm::vec3(1, 2, 3);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::STATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.5f);

    // Need to do one update so the world matrix is computed
    entity.update(0.0f);

    rb->createBody(world);
    EXPECT_TRUE(rb->hasBody());

    glm::vec3 pos = world.getBodyPosition(rb->getBodyId());
    EXPECT_NEAR(pos.x, 1.0f, 0.01f);
    EXPECT_NEAR(pos.y, 2.0f, 0.01f);
    EXPECT_NEAR(pos.z, 3.0f, 0.01f);

    rb->destroyBody();
    EXPECT_FALSE(rb->hasBody());

    world.shutdown();
}

TEST(RigidBody, CreateDynamicSphereBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("TestSphere");
    entity.transform.position = glm::vec3(0, 10, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::SPHERE;
    rb->shapeSize = glm::vec3(0.5f);
    rb->mass = 2.0f;

    rb->createBody(world);
    EXPECT_TRUE(rb->hasBody());
    EXPECT_EQ(world.getActiveBodyCount(), 1u);

    world.shutdown();
}

// /test-audit 2026-05-17 Ts19-CG1: destroyBody on a *dynamic* body was
// implicitly assumed to work because the static-box test covered the
// destroy path. Jolt's BodyInterface treats static and dynamic bodies
// differently on remove (the active-bodies list only contains dynamic
// ones), so a Jolt body-remove regression on dynamic bodies would not
// have been caught. This explicitly destroys a dynamic body and asserts
// the active-body count returns to zero.
TEST(RigidBody, DestroyDynamicBodyClearsActiveCount)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("FallingSphere");
    entity.transform.position = glm::vec3(0, 10, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::SPHERE;
    rb->shapeSize = glm::vec3(0.5f);
    rb->mass = 2.0f;

    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());
    ASSERT_EQ(world.getActiveBodyCount(), 1u);

    rb->destroyBody();
    EXPECT_FALSE(rb->hasBody());
    EXPECT_EQ(world.getActiveBodyCount(), 0u);

    world.shutdown();
}

TEST(RigidBody, CreateCapsuleBody)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("TestCapsule");
    entity.transform.position = glm::vec3(0, 5, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::CAPSULE;
    rb->shapeSize = glm::vec3(0.3f, 0.55f, 0.0f);  // radius, halfHeight

    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    // A Y-up capsule of radius 0.3 and cylinder half-height 0.55 spans
    // 0.3 on X and Z and 0.55 + 0.3 on Y from its centre.
    const JPH::AABox bounds =
        world.getBodyInterface().GetShape(rb->getBodyId())->GetLocalBounds();
    const JPH::Vec3 half = bounds.GetExtent();
    EXPECT_NEAR(half.GetX(), 0.3f, 1e-4f);
    EXPECT_NEAR(half.GetY(), 0.85f, 1e-4f);
    EXPECT_NEAR(half.GetZ(), 0.3f, 1e-4f);

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Dynamic body sync
// ---------------------------------------------------------------------------

TEST(RigidBody, DynamicBodySyncsToTransform)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Create floor
    JPH::BoxShape* floor = new JPH::BoxShape(JPH::Vec3(50, 0.5f, 50));
    world.createStaticBody(floor, glm::vec3(0, -0.5f, 0));

    Entity entity("FallingBox");
    entity.transform.position = glm::vec3(0, 5, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.25f);
    rb->mass = 1.0f;

    rb->createBody(world);

    float initialY = entity.transform.position.y;

    // Step physics and sync
    for (int i = 0; i < 30; ++i)
    {
        world.update(1.0f / 60.0f);
        rb->syncTransform();
    }

    // Entity transform should have been updated by physics
    EXPECT_LT(entity.transform.position.y, initialY);

    world.shutdown();
}

// 3D_E-1367 INV-2: while the world is paused (Edit mode) a dynamic body
// follows its entity, so a gizmo move sticks, and it is left at rest.
TEST(RigidBody, PausedDynamicFollowsEntity)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Crate");
    entity.transform.position = glm::vec3(0, 5, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.25f);
    rb->createBody(world);

    // Let it pick up speed, as a body does in Play.
    for (int i = 0; i < 20; ++i)
    {
        world.update(1.0f / 60.0f);
        rb->syncTransform();
    }
    ASSERT_GT(glm::length(toGlm(world.getBodyInterface().GetLinearVelocity(rb->getBodyId()))), 0.1f);

    // A gizmo move, as TransformCommand makes it: the pose physics wrote
    // is cleared, then the position set.
    world.setPaused(true);
    entity.transform.clearMatrixOverride();
    entity.transform.position = glm::vec3(3, 7, 0);
    entity.update(0.0f);
    rb->syncTransform();

    const glm::vec3 bodyPos = world.getBodyPosition(rb->getBodyId());
    EXPECT_NEAR(bodyPos.x, 3.0f, 1e-3f);
    EXPECT_NEAR(bodyPos.y, 7.0f, 1e-3f);
    EXPECT_NEAR(entity.transform.position.y, 7.0f, 1e-3f) << "the entity snapped back to the body";
    EXPECT_NEAR(glm::length(toGlm(world.getBodyInterface().GetLinearVelocity(rb->getBodyId()))), 0.0f, 1e-4f);
    EXPECT_NEAR(glm::length(toGlm(world.getBodyInterface().GetAngularVelocity(rb->getBodyId()))), 0.0f, 1e-4f);

    world.shutdown();
}

// Phase 10.9 Ph9: dynamic-body sync must preserve orientation past
// ±90° pitch. The previous code path round-tripped through
// `glm::eulerAngles`, which has a singularity at ±π/2 pitch — a
// tumbling body's quaternion would lose information frame-over-frame.
// The new code writes the quaternion-derived matrix into the Transform's
// matrix override, so the rendered orientation matches the physics
// orientation exactly even at the gimbal-lock pitch.
TEST(RigidBody, DynamicSyncSetsMatrixOverrideQuaternionExact_Ph9)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Tumbler");
    entity.transform.position = glm::vec3(0, 5, 0);
    // A turn about every axis, with the middle one at the Euler singularity: a
    // turn about one axis alone comes back whole even through Euler angles.
    const glm::quat targetRot =
        glm::angleAxis(glm::radians(50.0f), glm::vec3(0.0f, 0.0f, 1.0f))
        * glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f))
        * glm::angleAxis(glm::radians(35.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.25f);
    rb->mass = 1.0f;
    rb->createBody(world);

    // Push the body to the target orientation directly via the world.
    world.setBodyTransform(rb->getBodyId(), glm::vec3(0, 5, 0), targetRot);

    rb->syncTransform();

    // After Ph9, the local matrix carries the exact quaternion — the
    // override is set, and decomposing it should recover targetRot
    // within tight float tolerance, regardless of the Euler singularity.
    ASSERT_TRUE(entity.transform.hasMatrixOverride())
        << "Ph9: dynamic-body sync must populate the matrix override";
    const glm::mat4 m = entity.transform.getLocalMatrix();
    const glm::quat decoded = glm::quat_cast(m);
    // The turn between the two; its vector part is the sine of half its angle.
    // Through Euler angles it is about 3e-4, which a dot product does not show.
    const glm::quat between = glm::inverse(decoded) * targetRot;
    EXPECT_LT(glm::length(glm::vec3(between.x, between.y, between.z)), 1e-5f)
        << "matrix-override must encode the physics quaternion exactly "
           "(no Euler round-trip)";

    world.shutdown();
}

// ---------------------------------------------------------------------------
// Kinematic body sync
// ---------------------------------------------------------------------------

TEST(RigidBody, KinematicBodySyncsFromTransform)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Platform");
    entity.transform.position = glm::vec3(0, 0, 0);
    entity.update(0.0f);

    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::KINEMATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(2, 0.1f, 2);

    rb->createBody(world);

    // Move the entity transform and recompute world matrix
    entity.transform.position = glm::vec3(10, 5, -3);
    entity.update(0.0f);

    // Sync should push the new position to physics
    rb->syncTransform();

    glm::vec3 physPos = world.getBodyPosition(rb->getBodyId());
    EXPECT_NEAR(physPos.x, 10.0f, 0.01f);
    EXPECT_NEAR(physPos.y, 5.0f, 0.01f);
    EXPECT_NEAR(physPos.z, -3.0f, 0.01f);

    world.shutdown();
}

// 3D_E-0874: Transform::rotation is Euler degrees applied
// X, then Y, then Z. The kinematic sync read it as radians (glm::quat(vec3)),
// so a body set to 90 degrees about Y turned about 1.57 degrees.
TEST(RigidBody, KinematicBodyTakesTheEntitysRotation)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Door");
    entity.update(0.0f);
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::KINEMATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(1.0f, 2.0f, 0.1f);
    rb->createBody(world);

    entity.transform.rotation = glm::vec3(30.0f, 40.0f, 50.0f);
    entity.update(0.0f);
    rb->syncTransform();

    const glm::mat3 want(entity.getWorldMatrix());
    const glm::mat3 got = glm::mat3_cast(world.getBodyRotation(rb->getBodyId()));
    for (int c = 0; c < 3; ++c)
    {
        for (int r = 0; r < 3; ++r)
        {
            EXPECT_NEAR(got[c][r], want[c][r], 1e-3f) << "column " << c << " row " << r;
        }
    }
    world.shutdown();
}

// The dynamic sync writes the body's rotation back as the same Euler degrees,
// so the entity's own matrix (with no override) reproduces it.
TEST(RigidBody, DynamicBodyWritesRotationBackAsDegrees)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Crate");
    entity.update(0.0f);
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::DYNAMIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.5f);
    rb->createBody(world);

    const glm::quat q = glm::angleAxis(glm::radians(60.0f), glm::normalize(glm::vec3(1, 2, 3)));
    world.setBodyTransform(rb->getBodyId(), glm::vec3(0.0f), q);
    rb->syncTransform();

    Transform fromEuler;
    fromEuler.rotation = entity.transform.rotation;
    const glm::mat3 got(fromEuler.getLocalMatrix());
    const glm::mat3 want = glm::mat3_cast(q);
    for (int c = 0; c < 3; ++c)
    {
        for (int r = 0; r < 3; ++r)
        {
            EXPECT_NEAR(got[c][r], want[c][r], 1e-3f) << "column " << c << " row " << r;
        }
    }
    world.shutdown();
}

// ---------------------------------------------------------------------------
// Rotation from scaled, sheared, mirrored and parented world matrices
// (3D_E-0874 cold-read leads on bead6ea)
// ---------------------------------------------------------------------------

namespace
{

void expectMat3Near(const glm::mat3& got, const glm::mat3& want)
{
    for (int c = 0; c < 3; ++c)
    {
        for (int r = 0; r < 3; ++r)
        {
            EXPECT_NEAR(got[c][r], want[c][r], 1e-3f) << "column " << c << " row " << r;
        }
    }
}

RigidBody* addBox(Entity& entity, BodyMotionType type)
{
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = type;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.5f);
    return rb;
}

} // namespace

// createBody took quat_cast of the world matrix with its scale still in it,
// so a non-uniformly scaled body started turned the wrong way.
TEST(RigidBody, ScaledBodyStartsWithTheEntitysRotation)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Pillar");
    entity.transform.rotation = glm::vec3(0.0f, 0.0f, 30.0f);
    entity.transform.scale = glm::vec3(1.0f, 3.0f, 1.0f);
    entity.update(0.0f);
    auto* rb = addBox(entity, BodyMotionType::DYNAMIC);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    const glm::mat3 want = glm::mat3_cast(glm::angleAxis(glm::radians(30.0f), glm::vec3(0, 0, 1)));
    expectMat3Near(glm::mat3_cast(world.getBodyRotation(rb->getBodyId())), want);
    world.shutdown();
}

// A zero scale on one axis normalised a zero vector: NaN into Jolt.
TEST(RigidBody, KinematicFlatEntityGivesAFiniteRotation)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Decal");
    entity.update(0.0f);
    auto* rb = addBox(entity, BodyMotionType::KINEMATIC);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    entity.transform.rotation = glm::vec3(0.0f, 45.0f, 0.0f);
    entity.transform.scale = glm::vec3(1.0f, 1.0f, 0.0f);
    entity.update(0.0f);
    rb->syncTransform();

    const glm::mat3 want = glm::mat3_cast(glm::angleAxis(glm::radians(45.0f), glm::vec3(0, 1, 0)));
    expectMat3Near(glm::mat3_cast(world.getBodyRotation(rb->getBodyId())), want);
    world.shutdown();
}

// A mirrored entity (negative scale) has a basis with determinant -1, which
// no rotation matches; the body takes the entity's X and Y axes.
TEST(RigidBody, KinematicMirroredEntityKeepsItsXAndYAxes)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Mirrored");
    entity.update(0.0f);
    auto* rb = addBox(entity, BodyMotionType::KINEMATIC);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    entity.transform.rotation = glm::vec3(20.0f, 0.0f, 0.0f);
    entity.transform.scale = glm::vec3(1.0f, 1.0f, -1.0f);
    entity.update(0.0f);
    rb->syncTransform();

    const glm::mat3 want = glm::mat3_cast(glm::angleAxis(glm::radians(20.0f), glm::vec3(1, 0, 0)));
    expectMat3Near(glm::mat3_cast(world.getBodyRotation(rb->getBodyId())), want);
    world.shutdown();
}

// Writing a dynamic body's pose back must not turn a mirrored object round: a
// negative X or Y scale gives the body a half turn the entity does not have.
TEST(RigidBody, SyncKeepsAMirroredObjectAsItWas)
{
    for (const bool withMirroredParent : {false, true})
    {
        for (const glm::vec3& scale :
             {glm::vec3(1.0f, 2.0f, 3.0f), glm::vec3(-1.0f, 2.0f, 3.0f), glm::vec3(1.0f, -2.0f, 3.0f),
              glm::vec3(1.0f, 2.0f, -3.0f), glm::vec3(-1.0f, -2.0f, 3.0f)})
        {
            SCOPED_TRACE(::testing::Message() << (withMirroredParent ? "child, " : "root, ")
                                              << scale.x << " " << scale.y << " " << scale.z);
            PhysicsWorld world;
            ASSERT_TRUE(world.initialize());
            Entity root("Root");
            Entity* object = &root;
            if (withMirroredParent)
            {
                root.transform.scale = glm::vec3(-2.0f, 2.0f, 2.0f);
                root.transform.rotation = glm::vec3(0.0f, 40.0f, 0.0f);
                object = root.addChild(std::make_unique<Entity>("Child"));
            }
            object->transform.scale = scale;
            object->transform.rotation = glm::vec3(20.0f, 30.0f, -40.0f);
            root.update(0.0f);
            const glm::mat3 built(object->getWorldMatrix());

            auto* rb = addBox(*object, BodyMotionType::DYNAMIC);
            rb->createBody(world);
            for (int i = 0; i < 3; ++i)
            {
                root.update(0.0f);  // no physics step: the body has not moved
            }
            expectMat3Near(glm::mat3(object->getWorldMatrix()), built);

            // The Inspector's rotation and scale describe the same pose.
            Transform shown = object->transform;
            shown.clearMatrixOverride();
            expectMat3Near(glm::mat3(shown.getLocalMatrix()),
                           glm::mat3(object->transform.getLocalMatrix()));
            world.shutdown();
        }
    }
}

// A non-uniformly scaled parent with a rotated child shears the child's
// world basis. The body keeps the world X axis and the X-Y plane.
TEST(RigidBody, KinematicShearedChildKeepsItsWorldXAxis)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity parent("Stretched");
    parent.transform.scale = glm::vec3(1.0f, 3.0f, 1.0f);
    Entity* child = parent.addChild(std::make_unique<Entity>("Rotated"));
    child->transform.rotation = glm::vec3(0.0f, 0.0f, 45.0f);
    parent.update(0.0f);
    auto* rb = addBox(*child, BodyMotionType::KINEMATIC);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());
    rb->syncTransform();

    const glm::mat3 basis(child->getWorldMatrix());
    const glm::vec3 x = glm::normalize(basis[0]);
    const glm::vec3 z = glm::normalize(glm::cross(basis[0], basis[1]));
    const glm::mat3 want(x, glm::cross(z, x), z);
    expectMat3Near(glm::mat3_cast(world.getBodyRotation(rb->getBodyId())), want);
    world.shutdown();
}

// The dynamic sync wrote the body's WORLD pose into the entity's LOCAL
// transform, so a parented body landed offset by its parent.
TEST(RigidBody, ParentedDynamicBodyLandsAtItsWorldPose)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity parent("Cart");
    parent.transform.position = glm::vec3(10.0f, 0.0f, 0.0f);
    parent.transform.rotation = glm::vec3(0.0f, 90.0f, 0.0f);
    Entity* child = parent.addChild(std::make_unique<Entity>("Crate"));
    parent.update(0.0f);
    auto* rb = addBox(*child, BodyMotionType::DYNAMIC);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    const glm::vec3 pos(1.0f, 2.0f, 3.0f);
    const glm::quat q = glm::angleAxis(glm::radians(60.0f), glm::normalize(glm::vec3(1, 2, 3)));
    world.setBodyTransform(rb->getBodyId(), pos, q);
    rb->syncTransform();
    parent.update(0.0f);

    const glm::mat4 got = child->getWorldMatrix();
    EXPECT_NEAR(got[3].x, pos.x, 1e-3f);
    EXPECT_NEAR(got[3].y, pos.y, 1e-3f);
    EXPECT_NEAR(got[3].z, pos.z, 1e-3f);
    expectMat3Near(glm::mat3(got), glm::mat3_cast(q));
    world.shutdown();
}

// ---------------------------------------------------------------------------
// Clone
// ---------------------------------------------------------------------------

TEST(RigidBody, ClonePreservesConfiguration)
{
    RigidBody rb;
    rb.motionType = BodyMotionType::DYNAMIC;
    rb.shapeType = CollisionShapeType::SPHERE;
    rb.shapeSize = glm::vec3(1.5f);
    rb.mass = 5.0f;
    rb.friction = 0.8f;
    rb.restitution = 0.2f;

    auto cloned = rb.clone();
    auto* rbClone = static_cast<RigidBody*>(cloned.get());

    EXPECT_EQ(rbClone->motionType, BodyMotionType::DYNAMIC);
    EXPECT_EQ(rbClone->shapeType, CollisionShapeType::SPHERE);
    EXPECT_NEAR(rbClone->shapeSize.x, 1.5f, 0.001f);
    EXPECT_NEAR(rbClone->mass, 5.0f, 0.001f);
    EXPECT_NEAR(rbClone->friction, 0.8f, 0.001f);
    EXPECT_NEAR(rbClone->effectiveRestitution(), 0.2f, 0.001f);

    // Clone should not have a body
    EXPECT_FALSE(rbClone->hasBody());
}

// ---------------------------------------------------------------------------
// Force and impulse
// ---------------------------------------------------------------------------

TEST(RigidBody, ForceOnlyAffectsDynamic)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Three boxes far apart: one static, two dynamic. syncTransform() never
    // writes a static body back to its entity, so read the bodies themselves.
    auto makeBox = [&world](Entity& entity, BodyMotionType type, const glm::vec3& at)
    {
        entity.transform.position = at;
        entity.update(0.0f);
        auto* rb = entity.addComponent<RigidBody>();
        rb->motionType = type;
        rb->shapeType = CollisionShapeType::BOX;
        rb->shapeSize = glm::vec3(0.5f);
        rb->createBody(world);
        return rb;
    };
    Entity staticEntity("StaticBox");
    Entity forcedEntity("ForcedBox");
    Entity struckEntity("StruckBox");
    RigidBody* staticBody = makeBox(staticEntity, BodyMotionType::STATIC, glm::vec3(0.0f));
    RigidBody* forcedBody = makeBox(forcedEntity, BodyMotionType::DYNAMIC, glm::vec3(0.0f, 0.0f, 10.0f));
    RigidBody* struckBody = makeBox(struckEntity, BodyMotionType::DYNAMIC, glm::vec3(0.0f, 0.0f, 20.0f));
    ASSERT_TRUE(staticBody->hasBody());
    ASSERT_TRUE(forcedBody->hasBody());
    ASSERT_TRUE(struckBody->hasBody());

    // Each on a body of its own, so neither hides that the other does nothing.
    staticBody->addForce(glm::vec3(1000, 0, 0));
    staticBody->addImpulse(glm::vec3(1000, 0, 0));
    forcedBody->addForce(glm::vec3(1000, 0, 0));
    struckBody->addImpulse(glm::vec3(1000, 0, 0));
    world.update(1.0f / 60.0f);

    // Both do nothing to a static body, and move a dynamic one.
    const glm::vec3 staticPos = world.getBodyPosition(staticBody->getBodyId());
    EXPECT_NEAR(glm::length(staticPos), 0.0f, 1e-4f) << "the static body moved";
    // 1000 N on 1 kg for a sixtieth of a second: 17 m/s, 0.28 m in that step.
    EXPECT_GT(world.getBodyPosition(forcedBody->getBodyId()).x, 0.2f) << "the force did nothing";
    EXPECT_GT(world.getBodyPosition(struckBody->getBodyId()).x, 0.5f) << "the impulse did nothing";

    world.shutdown();
}

// C-251: a kinematic body was teleported (SetPositionAndRotation), so it had
// no velocity and could not carry or push a dynamic body. Now the world moves
// it to its entity's pose over the frame's physics steps, with the velocity
// that takes it there.
TEST(RigidBody, KinematicBodyMovesWithVelocity)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Platform");
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::KINEMATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(2.0f, 0.1f, 2.0f);
    entity.update(0.0f);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    const float dt = world.getFixedTimestep();
    entity.transform.position = glm::vec3(1.0f, 0.0f, 0.0f);
    entity.update(dt);  // RigidBody::update(dt) syncs the body.

    float stepVelocityX = 0.0f;
    world.update(dt, [&](float)
    {
        stepVelocityX = world.getBodyInterface().GetLinearVelocity(rb->getBodyId()).GetX();
    });
    EXPECT_NEAR(stepVelocityX, 1.0f / dt, 0.5f)
        << "a moving kinematic body needs the velocity of its move";
    EXPECT_NEAR(world.getBodyPosition(rb->getBodyId()).x, 1.0f, 0.01f);

    world.shutdown();
}

namespace
{

/// What a kinematic platform did while its entity moved and then stopped.
struct KinematicTrack
{
    float worstGap = 0.0f;        ///< |body - entity| after a frame that stepped.
    float worstOvershoot = 0.0f;  ///< How far the body got ahead of its entity.
    float worstHoldGap = 0.0f;    ///< |body - entity| after the entity stopped.
    float endSpeed = 0.0f;        ///< Body speed after the last frame.
    int movingSteps = 0;          ///< Physics steps while the entity moved.
    int holdSteps = 0;            ///< And after it stopped. The gaps need steps to show.
};

/// Moves a kinematic platform's entity at 1 m/s along x for @p movingFrames
/// frames of @p frameDt, holds it still for @p holdFrames more, and records
/// where the body ends each frame. Runs the scene update before the physics
/// update, as the engine does.
void driveKinematic(float frameDt, int movingFrames, int holdFrames, KinematicTrack& out)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    Entity entity("Platform");
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::KINEMATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(1.0f, 0.1f, 1.0f);
    entity.update(0.0f);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    for (int frame = 0; frame < movingFrames + holdFrames; ++frame)
    {
        if (frame < movingFrames)
        {
            entity.transform.position.x += frameDt;
        }
        entity.update(frameDt);
        int steps = 0;
        world.update(frameDt, [&](float) { ++steps; });
        (frame < movingFrames ? out.movingSteps : out.holdSteps) += steps;

        const float bodyX = world.getBodyPosition(rb->getBodyId()).x;
        const float entityX = entity.transform.position.x;
        out.worstOvershoot = std::max(out.worstOvershoot, bodyX - entityX);
        if (steps > 0)
        {
            const float gap = std::abs(bodyX - entityX);
            out.worstGap = std::max(out.worstGap, gap);
            if (frame >= movingFrames)
            {
                out.worstHoldGap = std::max(out.worstHoldGap, gap);
            }
        }
    }
    out.endSpeed = world.getBodyInterface().GetLinearVelocity(rb->getBodyId()).Length();
    world.shutdown();
}

} // namespace

// C-251 review: the move used the frame time, so at 200 FPS (a step every
// 3.3 frames) the body overshot its entity and swung ever wider.
TEST(RigidBody, KinematicBodyEndsHighRateFramesAtItsTarget)
{
    KinematicTrack track;
    driveKinematic(1.0f / 200.0f, 20, 0, track);
    EXPECT_NEAR(track.movingSteps, 6, 1);  // a tenth of a second; the last step falls on its end
    EXPECT_LT(track.worstGap, 1e-4f) << "the body missed its entity after a step";
    EXPECT_LT(track.worstOvershoot, 1e-4f) << "the body ran ahead of its entity";
}

// A 2.5-step frame runs 2 steps, then 3: the body must still end each frame
// where its entity is, not short of it or past it.
TEST(RigidBody, KinematicBodyEndsMultiStepFramesAtItsTarget)
{
    KinematicTrack track;
    driveKinematic(2.5f / 60.0f, 12, 0, track);
    EXPECT_NEAR(track.movingSteps, 30, 1);
    EXPECT_LT(track.worstGap, 1e-4f) << "the body missed its entity after a step";
    EXPECT_LT(track.worstOvershoot, 1e-4f) << "the body ran ahead of its entity";
}

// Once its entity stops, the body stops there: no drift, no swinging.
TEST(RigidBody, StoppedKinematicBodyComesToRest)
{
    KinematicTrack track;
    driveKinematic(1.0f / 200.0f, 20, 40, track);
    EXPECT_NEAR(track.movingSteps, 6, 1);
    EXPECT_NEAR(track.holdSteps, 12, 1);
    EXPECT_LT(track.worstHoldGap, 1e-4f) << "the body did not settle on its entity";
    EXPECT_LT(track.endSpeed, 1e-4f) << "the stopped body kept moving";
}

// While the world is paused (Edit mode) nothing steps, so a kinematic body is
// placed where its entity is at once, with no velocity left over for Play.
TEST(RigidBody, PausedKinematicBodyIsPlacedAtOnce)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    world.setPaused(true);

    Entity entity("Door");
    auto* rb = entity.addComponent<RigidBody>();
    rb->motionType = BodyMotionType::KINEMATIC;
    rb->shapeType = CollisionShapeType::BOX;
    rb->shapeSize = glm::vec3(0.5f, 1.0f, 0.1f);
    entity.update(0.0f);
    rb->createBody(world);

    entity.transform.position = glm::vec3(0.0f, 0.0f, 3.0f);
    entity.update(1.0f / 60.0f);

    EXPECT_NEAR(world.getBodyPosition(rb->getBodyId()).z, 3.0f, 0.01f);
    EXPECT_TRUE(world.getBodyInterface().GetLinearVelocity(rb->getBodyId()).IsNearZero());

    world.shutdown();
}

// C-492: a box, sphere or capsule too small to build was refused with no log
// line, while a bad convex hull was reported, so the missing body left no trace.
TEST(RigidBody, TooSmallShapeIsReported)
{
    struct Case
    {
        CollisionShapeType type;
        glm::vec3 size;
    };
    const Case cases[] = {
        {CollisionShapeType::BOX, glm::vec3(0.0005f, 1.0f, 1.0f)},
        {CollisionShapeType::SPHERE, glm::vec3(0.0f)},
        {CollisionShapeType::CAPSULE, glm::vec3(0.5f, 0.0f, 0.0f)},
    };

    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    for (const Case& c : cases)
    {
        Entity entity("Tiny");
        auto* rb = entity.addComponent<RigidBody>();
        rb->shapeType = c.type;
        rb->shapeSize = c.size;

        Logger::clearEntries();
        rb->createBody(world);
        EXPECT_FALSE(rb->hasBody());

        size_t warnings = 0;
        for (const LogEntry& entry : Logger::getEntries())
        {
            if (entry.level == LogLevel::Warning
                && entry.message.find("RigidBody") != std::string::npos)
            {
                ++warnings;
            }
        }
        EXPECT_EQ(warnings, 1u) << "shape type " << static_cast<int>(c.type);
    }
    world.shutdown();
}

namespace
{

/// Expects a floor of two triangles, which meet at the edge x = z, to push a
/// ball beside that edge straight up.
void expectNoInnerEdge(const std::vector<glm::vec3>& vertices, const std::vector<uint32_t>& indices)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Entity floor("Floor");
    auto* rb = floor.addComponent<RigidBody>();
    rb->shapeType = CollisionShapeType::MESH;
    rb->collisionVertices = vertices;
    rb->collisionIndices = indices;
    floor.update(0.0f);
    rb->createBody(world);
    ASSERT_TRUE(rb->hasBody());

    // A ball that reaches a little into the floor beside the edge x = z.
    const JPH::RefConst<JPH::Shape> ball = new JPH::SphereShape(0.5f);
    const JPH::RefConst<JPH::Shape> mesh = world.getBodyInterface().GetShape(rb->getBodyId());
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> hits;
    JPH::CollisionDispatch::sCollideShapeVsShape(ball.GetPtr(), mesh.GetPtr(),
        JPH::Vec3::sOne(), JPH::Vec3::sOne(),
        JPH::Mat44::sTranslation(JPH::Vec3(0.1f, 0.45f, -0.1f)), JPH::Mat44::sIdentity(),
        JPH::SubShapeIDCreator(), JPH::SubShapeIDCreator(), JPH::CollideShapeSettings(), hits);
    EXPECT_EQ(hits.mHits.size(), 2u) << "it touches both triangles";
    for (const JPH::CollideShapeResult& hit : hits.mHits)
    {
        EXPECT_NEAR(hit.mPenetrationAxis.Normalized().GetY(), -1.0f, 1e-3f);
    }
    rb->destroyBody();
    world.shutdown();
}

}  // namespace

// 3D_E-1604: a mesh shaded flat shares no vertex between its triangles. Jolt then
// took every inner edge of a floor for an outer one, and pushed sideways there.
TEST(RigidBody, AFlatFloorOfSeparateTrianglesHasNoInnerEdges_1604)
{
    expectNoInnerEdge({{-2, 0, -2}, {-2, 0, 2}, {2, 0, 2}, {-2, 0, -2}, {2, 0, 2}, {2, 0, -2}},
                      {0, 1, 2, 3, 4, 5});
}

// Each triangle again, reversed and with vertices of its own.
TEST(RigidBody, ADoubleSidedFloorHasNoInnerEdges_1604)
{
    expectNoInnerEdge({{-2, 0, -2}, {-2, 0, 2}, {2, 0, 2}, {-2, 0, -2}, {2, 0, 2}, {2, 0, -2},
                       {2, 0, 2}, {-2, 0, 2}, {-2, 0, -2}, {2, 0, -2}, {2, 0, 2}, {-2, 0, -2}},
                      {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
}
