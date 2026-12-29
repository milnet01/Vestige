// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_pressure_plate.cpp
/// @brief Unit tests for PressurePlateComponent configuration and state.

#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/pressure_plate_component.h"

#include <gtest/gtest.h>

#include <memory>
#include <vector>

using namespace Vestige;

// =============================================================================
// Default construction
// =============================================================================

TEST(PressurePlateTest, DefaultNotActivated)
{
    PressurePlateComponent plate;
    EXPECT_FALSE(plate.isActivated());
}

TEST(PressurePlateTest, DefaultDetectionRadius)
{
    PressurePlateComponent plate;
    EXPECT_FLOAT_EQ(plate.detectionRadius, 1.0f);
}

TEST(PressurePlateTest, DefaultDetectionHeight)
{
    PressurePlateComponent plate;
    EXPECT_FLOAT_EQ(plate.detectionHeight, 0.5f);
}

TEST(PressurePlateTest, DefaultQueryInterval)
{
    PressurePlateComponent plate;
    EXPECT_FLOAT_EQ(plate.queryInterval, 0.1f);
}

TEST(PressurePlateTest, DefaultNotInverted)
{
    PressurePlateComponent plate;
    EXPECT_FALSE(plate.inverted);
}

TEST(PressurePlateTest, DefaultOverlapCountZero)
{
    PressurePlateComponent plate;
    EXPECT_EQ(plate.getOverlapCount(), 0u);
}

TEST(PressurePlateTest, DefaultEnabled)
{
    PressurePlateComponent plate;
    EXPECT_TRUE(plate.isEnabled());
}

// =============================================================================
// Configuration setters
// =============================================================================

TEST(PressurePlateTest, SetEnabled)
{
    PressurePlateComponent plate;
    plate.setEnabled(false);
    EXPECT_FALSE(plate.isEnabled());

    plate.setEnabled(true);
    EXPECT_TRUE(plate.isEnabled());
}

// =============================================================================
// Clone behavior
// =============================================================================

// Phase 10.9 Slice 18 Ts1 cleanup: dropped `CloneReturnsNonNull` — a
// tautological smoke-test of `clone() != nullptr`. `CloneCopiesConfiguration`
// and `CloneDoesNotCopyRuntimeState` below already exercise the same
// contract and would fail with a non-null assertion if clone returned
// nullptr.

TEST(PressurePlateTest, CloneCopiesConfiguration)
{
    PressurePlateComponent plate;
    plate.detectionRadius = 3.0f;
    plate.detectionHeight = 1.5f;
    plate.queryInterval = 0.25f;
    plate.inverted = true;

    auto cloned = plate.clone();
    ASSERT_NE(cloned, nullptr);

    auto* clonedPlate = dynamic_cast<PressurePlateComponent*>(cloned.get());
    ASSERT_NE(clonedPlate, nullptr);

    EXPECT_FLOAT_EQ(clonedPlate->detectionRadius, 3.0f);
    EXPECT_FLOAT_EQ(clonedPlate->detectionHeight, 1.5f);
    EXPECT_FLOAT_EQ(clonedPlate->queryInterval, 0.25f);
    EXPECT_TRUE(clonedPlate->inverted);
}

TEST(PressurePlateTest, CloneDoesNotCopyCallbacks)
{
    PressurePlateComponent plate;
    bool callbackFired = false;
    plate.onActivate = [&callbackFired]() { callbackFired = true; };

    auto cloned = plate.clone();
    auto* clonedPlate = dynamic_cast<PressurePlateComponent*>(cloned.get());
    ASSERT_NE(clonedPlate, nullptr);

    // Cloned plate should not have the callback
    EXPECT_FALSE(static_cast<bool>(clonedPlate->onActivate));
    EXPECT_FALSE(callbackFired);
}

// =============================================================================
// Update
// =============================================================================

// 3D_E-0874: the floor a plate sits on is not something standing on it.
// Only moving bodies press a plate; static scenery never does.
TEST(PressurePlateTest, FloorUnderPlateDoesNotPressIt)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Static floor whose top sits at Y=0, the plate's own height.
    Entity floor("Floor");
    floor.transform.position = glm::vec3(0.0f, -0.5f, 0.0f);
    auto* floorBody = floor.addComponent<RigidBody>();
    floorBody->motionType = BodyMotionType::STATIC;
    floorBody->shapeType = CollisionShapeType::BOX;
    floorBody->shapeSize = glm::vec3(50.0f, 0.5f, 50.0f);
    floor.update(0.0f);
    floorBody->createBody(world);

    Entity plateEntity("Plate");
    auto* plate = plateEntity.addComponent<PressurePlateComponent>();
    plate->setPhysicsWorld(&world);

    plate->update(1.0f);
    EXPECT_FALSE(plate->isActivated()) << "the floor alone pressed the plate";

    // Control: a loose box on the plate does press it.
    Entity box("Box");
    box.transform.position = glm::vec3(0.0f, 0.5f, 0.0f);
    auto* boxBody = box.addComponent<RigidBody>();
    boxBody->motionType = BodyMotionType::DYNAMIC;
    boxBody->shapeType = CollisionShapeType::BOX;
    boxBody->shapeSize = glm::vec3(0.25f);
    box.update(0.0f);
    boxBody->createBody(world);

    plate->update(1.0f);
    EXPECT_TRUE(plate->isActivated());
    EXPECT_EQ(plate->getOverlapCount(), 1u);
}

// =============================================================================
// Configuration and callbacks, observed through real overlap queries
// =============================================================================

namespace
{

// A plate at the origin in an empty physics world (no floor), plus loose
// boxes placed around it. The plate only queries; nothing steps physics, so
// each box stays where it was put.
struct PlateScene
{
    PhysicsWorld world;
    Entity plateEntity{"Plate"};
    PressurePlateComponent* plate = nullptr;
    std::vector<std::unique_ptr<Entity>> boxes;

    PlateScene()
    {
        EXPECT_TRUE(world.initialize());
        plate = plateEntity.addComponent<PressurePlateComponent>();
        plate->setPhysicsWorld(&world);
    }

    RigidBody* addBox(const glm::vec3& at)
    {
        boxes.push_back(std::make_unique<Entity>("Box"));
        Entity& box = *boxes.back();
        box.transform.position = at;
        box.update(0.0f);
        auto* body = box.addComponent<RigidBody>();
        body->motionType = BodyMotionType::DYNAMIC;
        body->shapeType = CollisionShapeType::BOX;
        body->shapeSize = glm::vec3(0.25f);
        body->createBody(world);
        return body;
    }
};

}  // namespace

TEST(PressurePlateTest, CallbacksFireOnPressAndRelease)
{
    PlateScene scene;
    int activations = 0;
    int deactivations = 0;
    scene.plate->onActivate = [&activations]() { ++activations; };
    scene.plate->onDeactivate = [&deactivations]() { ++deactivations; };

    RigidBody* box = scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));
    scene.plate->update(1.0f);
    EXPECT_EQ(activations, 1);
    EXPECT_EQ(deactivations, 0);

    box->destroyBody();
    scene.plate->update(1.0f);
    EXPECT_EQ(activations, 1);
    EXPECT_EQ(deactivations, 1);
}

// A step of 1 s is past the query interval, so each update reaches the checks
// after it.
TEST(PressurePlateTest, UpdateWithoutPhysicsWorldDoesNotCrash)
{
    Entity entity("Plate");
    auto* plate = entity.addComponent<PressurePlateComponent>();
    plate->update(1.0f);
    EXPECT_FALSE(plate->isActivated());
}

TEST(PressurePlateTest, SetPhysicsWorldToNull)
{
    PlateScene scene;
    scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));
    scene.plate->setPhysicsWorld(nullptr);
    scene.plate->update(1.0f);
    EXPECT_FALSE(scene.plate->isActivated());
}

TEST(PressurePlateTest, DisabledPlateIsNotPressed)
{
    PlateScene scene;
    scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));
    scene.plate->setEnabled(false);
    scene.plate->update(1.0f);
    EXPECT_FALSE(scene.plate->isActivated());

    scene.plate->setEnabled(true);
    scene.plate->update(1.0f);
    EXPECT_TRUE(scene.plate->isActivated());
}

TEST(PressurePlateTest, CloneDoesNotCopyRuntimeState)
{
    PlateScene scene;
    scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));
    scene.plate->update(1.0f);
    ASSERT_TRUE(scene.plate->isActivated());
    ASSERT_EQ(scene.plate->getOverlapCount(), 1u);

    const auto cloned = scene.plate->clone();
    const auto* clonedPlate = dynamic_cast<PressurePlateComponent*>(cloned.get());
    ASSERT_NE(clonedPlate, nullptr);
    EXPECT_FALSE(clonedPlate->isActivated());
    EXPECT_EQ(clonedPlate->getOverlapCount(), 0u);
}

TEST(PressurePlateTest, InvertedPlateIsActiveOnlyWhileEmpty)
{
    PlateScene scene;
    scene.plate->inverted = true;

    scene.plate->update(1.0f);
    EXPECT_TRUE(scene.plate->isActivated()) << "an empty inverted plate must be active";

    scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));
    scene.plate->update(1.0f);
    EXPECT_FALSE(scene.plate->isActivated()) << "a pressed inverted plate must be inactive";
}

TEST(PressurePlateTest, DetectionRadiusSetsTheReach)
{
    // The box's near face is 1.75 m from the detection centre.
    PlateScene scene;
    scene.addBox(glm::vec3(2.0f, 0.5f, 0.0f));

    scene.plate->update(1.0f);  // default radius 1 m
    EXPECT_FALSE(scene.plate->isActivated());

    scene.plate->detectionRadius = 2.5f;
    scene.plate->update(1.0f);
    EXPECT_TRUE(scene.plate->isActivated());
}

TEST(PressurePlateTest, QueryIntervalSpacesTheChecks)
{
    PlateScene scene;
    scene.plate->queryInterval = 0.5f;
    scene.addBox(glm::vec3(0.0f, 0.5f, 0.0f));

    scene.plate->update(0.3f);
    EXPECT_FALSE(scene.plate->isActivated()) << "checked before the interval was up";

    scene.plate->update(0.3f);
    EXPECT_TRUE(scene.plate->isActivated()) << "not checked once the interval was up";
}

// =============================================================================
// Phase 10.9 Slice 3 S6 — computePressurePlateCenter uses the entity's
// world position, not its local transform. A plate parented under
// another entity must fire the trigger at its rendered location,
// not at the parent's origin.
// =============================================================================

TEST(PressurePlateCenter, UnparentedEntityPlacesCenterAboveLocalPosition_S6)
{
    Entity plateEntity("Plate");
    plateEntity.transform.position = glm::vec3(2.0f, 3.0f, 4.0f);

    const glm::vec3 c = computePressurePlateCenter(plateEntity, 0.5f);

    EXPECT_FLOAT_EQ(c.x, 2.0f);
    EXPECT_FLOAT_EQ(c.y, 3.5f);  // 3.0 + 0.5 detectionHeight
    EXPECT_FLOAT_EQ(c.z, 4.0f);
}

TEST(PressurePlateCenter, ChildOfTranslatedParentUsesWorldPosition_S6)
{
    // Parent at (10, 0, 0). Child at local (2, 3, 4). World = (12, 3, 4).
    // With detectionHeight = 0.5, centre must be (12, 3.5, 4).
    Entity parent("Parent");
    parent.transform.position = glm::vec3(10.0f, 0.0f, 0.0f);
    Entity* child =
        parent.addChild(std::make_unique<Entity>("PlateChild"));
    child->transform.position = glm::vec3(2.0f, 3.0f, 4.0f);

    const glm::vec3 c = computePressurePlateCenter(*child, 0.5f);

    EXPECT_FLOAT_EQ(c.x, 12.0f)
        << "parent translation must cascade into the plate's overlap-query "
           "centre — a plate parented under a moving rig was firing its "
           "trigger at the rig's origin";
    EXPECT_FLOAT_EQ(c.y, 3.5f);
    EXPECT_FLOAT_EQ(c.z, 4.0f);
}

TEST(PressurePlateCenter, GrandchildCascadesThroughFullHierarchy_S6)
{
    // Grandparent (100, 0, 0) → parent (local 10, 0, 0) → plate (local 2, 3, 4).
    // Plate world = (112, 3, 4). Centre with height 0.5 = (112, 3.5, 4).
    Entity grandparent("GP");
    grandparent.transform.position = glm::vec3(100.0f, 0.0f, 0.0f);
    Entity* parent =
        grandparent.addChild(std::make_unique<Entity>("Parent"));
    parent->transform.position = glm::vec3(10.0f, 0.0f, 0.0f);
    Entity* plate =
        parent->addChild(std::make_unique<Entity>("Plate"));
    plate->transform.position = glm::vec3(2.0f, 3.0f, 4.0f);

    const glm::vec3 c = computePressurePlateCenter(*plate, 0.5f);

    EXPECT_FLOAT_EQ(c.x, 112.0f);
    EXPECT_FLOAT_EQ(c.y, 3.5f);
    EXPECT_FLOAT_EQ(c.z, 4.0f);
}

TEST(PressurePlateCenter, ZeroDetectionHeightPutsCenterAtWorldPosition_S6)
{
    Entity plateEntity("Flat");
    plateEntity.transform.position = glm::vec3(5.0f, 0.0f, -2.0f);

    const glm::vec3 c = computePressurePlateCenter(plateEntity, 0.0f);

    EXPECT_FLOAT_EQ(c.x, 5.0f);
    EXPECT_FLOAT_EQ(c.y, 0.0f);
    EXPECT_FLOAT_EQ(c.z, -2.0f);
}
