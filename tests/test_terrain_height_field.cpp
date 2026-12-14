// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_height_field.cpp
/// @brief Tests for createTerrainHeightFieldShape — the Jolt collider that
///        keeps the physics walker on raised terrain (3D_E-0757).
#include "physics/terrain_height_field.h"
#include "physics/physics_character_controller.h"
#include "physics/physics_world.h"
#include "physics_test_helpers.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <vector>

using namespace Vestige;

namespace
{

// No Y=0 floor: the height field must hold the character up on its own.
class TerrainHeightFieldTest : public ::Vestige::Testing::PhysicsWorldFixture
{
protected:
    bool wantFloor() const override { return false; }
};

constexpr int SIDE = 33;
constexpr float HEIGHT_SCALE = 50.0f;

// A SIDE x SIDE grid centred on the world origin, 1 m apart.
TerrainHeightFieldDesc makeDesc(float (*height01)(int x, int z))
{
    TerrainHeightFieldDesc desc;
    desc.sampleCount = SIDE;
    desc.origin = glm::vec3(-16.0f, 0.0f, -16.0f);
    desc.heightScale = HEIGHT_SCALE;
    desc.heights01.resize(static_cast<size_t>(SIDE) * SIDE);
    for (int z = 0; z < SIDE; ++z)
    {
        for (int x = 0; x < SIDE; ++x)
        {
            desc.heights01[static_cast<size_t>(z) * SIDE + x] = height01(x, z);
        }
    }
    return desc;
}

// 0.14 * 50 = 7 m, the meadow's base height.
float flatMeadow01(int /*x*/, int /*z*/) { return 0.14f; }

// Rises 0.5 m per metre along X, from 5 m at the west edge.
float rampAlongX01(int x, int /*z*/) { return (5.0f + 0.5f * static_cast<float>(x)) / HEIGHT_SCALE; }

} // namespace

TEST(TerrainHeightField, MalformedDescGivesNoShape)
{
    TerrainHeightFieldDesc empty;
    EXPECT_EQ(createTerrainHeightFieldShape(empty), nullptr);

    TerrainHeightFieldDesc wrongCount = makeDesc(flatMeadow01);
    wrongCount.heights01.pop_back();
    EXPECT_EQ(createTerrainHeightFieldShape(wrongCount), nullptr);
}

TEST_F(TerrainHeightFieldTest, WalkerSettlesOnRaisedTerrain)
{
    JPH::ShapeRefC shape = createTerrainHeightFieldShape(makeDesc(flatMeadow01));
    ASSERT_NE(shape, nullptr);
    world.createStaticBody(shape.GetPtr(), glm::vec3(0.0f));

    PhysicsControllerConfig config;
    config.gravity = glm::vec3(0, -9.81f, 0);
    PhysicsCharacterController ctrl;
    ASSERT_TRUE(ctrl.initialize(world, glm::vec3(0, 10, 0), config));

    for (int i = 0; i < 180; ++i)
    {
        ctrl.update(1.0f / 60.0f, glm::vec3(0.0f));
    }

    EXPECT_NEAR(ctrl.getPosition().y, 7.0f, 0.1f);
    EXPECT_TRUE(ctrl.isOnGround());
}

TEST_F(TerrainHeightFieldTest, SurfaceMatchesTheHeightmapOnASlope)
{
    JPH::ShapeRefC shape = createTerrainHeightFieldShape(makeDesc(rampAlongX01));
    ASSERT_NE(shape, nullptr);
    world.createStaticBody(shape.GetPtr(), glm::vec3(0.0f));

    // Sample x = 10 is world X -6 and stands at 5 + 0.5 * 10 = 10 m.
    // Halfway to the next sample (X -5.5) the surface is at 10.25 m.
    for (const glm::vec2 xy : {glm::vec2(-6.0f, 10.0f), glm::vec2(-5.5f, 10.25f)})
    {
        JPH::BodyID hitBody;
        float hitDistance = 0.0f;
        ASSERT_TRUE(world.rayCast(glm::vec3(xy.x, 100.0f, 3.0f), glm::vec3(0, -1, 0),
                                  200.0f, hitBody, hitDistance))
            << "x " << xy.x;
        EXPECT_NEAR(100.0f - hitDistance, xy.y, 0.05f) << "x " << xy.x;
    }
}

// Samples, spacing and height scale come from files, so values that are not
// finite or not positive are refused before they reach Jolt (C-706).
TEST_F(TerrainHeightFieldTest, NonFiniteOrNonPositiveInputsAreRefused)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    ASSERT_NE(createTerrainHeightFieldShape(makeDesc(flatMeadow01)), nullptr);  // the control case

    TerrainHeightFieldDesc badSample = makeDesc(flatMeadow01);
    badSample.heights01[10] = nan;
    EXPECT_EQ(createTerrainHeightFieldShape(badSample), nullptr);

    TerrainHeightFieldDesc infSample = makeDesc(flatMeadow01);
    infSample.heights01[10] = inf;
    EXPECT_EQ(createTerrainHeightFieldShape(infSample), nullptr);

    TerrainHeightFieldDesc zeroSpacing = makeDesc(flatMeadow01);
    zeroSpacing.spacingX = 0.0f;
    EXPECT_EQ(createTerrainHeightFieldShape(zeroSpacing), nullptr);

    TerrainHeightFieldDesc nanSpacing = makeDesc(flatMeadow01);
    nanSpacing.spacingZ = nan;
    EXPECT_EQ(createTerrainHeightFieldShape(nanSpacing), nullptr);

    TerrainHeightFieldDesc negScale = makeDesc(flatMeadow01);
    negScale.heightScale = -1.0f;
    EXPECT_EQ(createTerrainHeightFieldShape(negScale), nullptr);

    TerrainHeightFieldDesc badOrigin = makeDesc(flatMeadow01);
    badOrigin.origin.x = inf;
    EXPECT_EQ(createTerrainHeightFieldShape(badOrigin), nullptr);
}

// 3D_E-1081: the terrain collider is tagged with what most of it is painted
// with, so footsteps on a grass meadow sound of grass.
TEST(TerrainSurfaceMaterial, DominantSplatChannelPicksTheMaterial)
{
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(60.0, 20.0, 10.0, 10.0)), SurfaceMaterial::Grass);
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(1.0, 5.0, 2.0, 0.0)), SurfaceMaterial::Stone);
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(1.0, 2.0, 5.0, 0.0)), SurfaceMaterial::Dirt);
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(1.0, 2.0, 0.0, 5.0)), SurfaceMaterial::Sand);
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(0.0)), SurfaceMaterial::Default);
}

TEST(TerrainSurfaceMaterial, ATieGoesToTheEarlierChannel)
{
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(5.0, 5.0, 0.0, 0.0)), SurfaceMaterial::Grass);
    EXPECT_EQ(dominantTerrainMaterial(glm::dvec4(0.0, 3.0, 3.0, 3.0)), SurfaceMaterial::Stone);
}

// A large terrain's totals keep every texel's weight: a float total stops
// adding 0.4s exactly past a million texels.
TEST(TerrainSurfaceMaterial, SplatTotalsKeepSmallWeightsOnALargeTerrain)
{
    const std::vector<glm::vec4> texels(std::size_t{1} << 22, glm::vec4(0.4f, 0.6f, 0.0f, 0.0f));
    const glm::dvec4 totals = sumSplatWeights(texels);
    const double count = static_cast<double>(texels.size());
    EXPECT_NEAR(totals.x, static_cast<double>(0.4f) * count, 1.0);
    EXPECT_NEAR(totals.y, static_cast<double>(0.6f) * count, 1.0);
}

class TerrainSurfaceTagGlTest : public ::Vestige::Test::GLTestFixture
{
};

// Painting the terrain re-tags its body once the stroke settles; the
// height-field collider itself is not rebuilt.
TEST_F(TerrainSurfaceTagGlTest, PaintingRetagsTheTerrainBody)
{
    Terrain terrain;
    TerrainConfig config;
    config.width = 9;
    config.depth = 9;
    config.gridResolution = 9;
    config.maxLodLevels = 2;
    ASSERT_TRUE(terrain.initialize(config));

    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    const JPH::BodyID body =
        world.createStaticBody(new JPH::BoxShape(JPH::Vec3(1.0f, 1.0f, 1.0f)), glm::vec3(0.0f));
    const auto totals = [&terrain]() { return terrain.getSplatTotals(); };

    TerrainSurfaceTag surfaceTag;
    surfaceTag.tag(world, body, terrain.getSplatRevision(), terrain.getSplatTotals());
    EXPECT_EQ(world.getSurfaceMaterial(body), SurfaceMaterial::Grass);  // a new terrain is all R
    EXPECT_FALSE(surfaceTag.update(world, body, terrain.getSplatRevision(), totals));

    // A brush stroke paints the whole terrain sand.
    for (int z = 0; z < config.depth; ++z)
    {
        for (int x = 0; x < config.width; ++x)
        {
            terrain.setSplatWeight(x, z, 0, 0.0f);
            terrain.setSplatWeight(x, z, 3, 1.0f);
        }
    }
    EXPECT_FALSE(surfaceTag.update(world, body, terrain.getSplatRevision(), totals))
        << "the stroke has not settled yet";
    EXPECT_TRUE(surfaceTag.update(world, body, terrain.getSplatRevision(), totals));
    EXPECT_EQ(world.getSurfaceMaterial(body), SurfaceMaterial::Sand);

    world.destroyBody(body);
    world.shutdown();
    terrain.shutdown();
}
