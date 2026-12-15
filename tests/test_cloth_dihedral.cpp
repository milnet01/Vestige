// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cloth_dihedral.cpp
/// @brief 3D_E-1285 (C-197) — the cloth bending constraint's angle and
///        gradients, and each backend's solve of it.
///
/// The solver used unit face normals times the edge length as gradients,
/// which are not the angle's gradients: each triangle's terms were scaled by
/// twice its area, so the bending stiffness changed with triangle size. The
/// angle was unsigned, so a fold the wrong way round looked satisfied.
#include "physics/cloth_dihedral.h"
#include "physics/cloth_simulator.h"
#include "physics/gpu_cloth_simulator.h"
#include "cloth_test_helpers.h"
#include "gl_test_fixture.h"

#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

using namespace Vestige;

namespace
{

using Quad = std::array<glm::vec3, 4>;

float angleOf(const Quad& q)
{
    return computeDihedralAngle(q[0], q[1], q[2], q[3]).angle;
}

// Two triangles of different sizes, bent about the shared edge p2-p3.
const Quad kBent = {glm::vec3(0.3f, 0.9f, -0.4f),     // wing of the small triangle
                    glm::vec3(-0.2f, -2.5f, -1.1f),   // wing of the large triangle
                    glm::vec3(-0.6f, 0.1f, 0.2f),     // edge start
                    glm::vec3(0.8f, -0.2f, 0.1f)};    // edge end

} // namespace

TEST(ClothDihedral, GradientsAreTheAnglesFiniteDifferenceGradients)
{
    const DihedralAngle d = computeDihedralAngle(kBent[0], kBent[1], kBent[2], kBent[3]);
    ASSERT_TRUE(d.valid);

    const float h = 1e-3f;
    for (int v = 0; v < 4; ++v)
    {
        for (int k = 0; k < 3; ++k)
        {
            Quad plus = kBent;
            Quad minus = kBent;
            plus[v][k] += h;
            minus[v][k] -= h;
            const float fd = (angleOf(plus) - angleOf(minus)) / (2.0f * h);
            EXPECT_NEAR(d.grad[v][k], fd, 2e-3f + 1e-2f * std::abs(fd))
                << "vertex " << v << " axis " << k;
        }
    }
}

TEST(ClothDihedral, FoldingTheOtherWayFlipsTheAnglesSign)
{
    // Mirror the wings through the plane of the flat pair: same size of fold,
    // opposite direction.
    const Quad up = {glm::vec3(0.0f, 1.0f, 0.3f), glm::vec3(0.0f, -1.0f, 0.3f),
                     glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f)};
    Quad down = up;
    down[0].z = -0.3f;
    down[1].z = -0.3f;

    const float a = angleOf(up);
    ASSERT_GT(std::abs(a), 0.1f);
    EXPECT_NEAR(angleOf(down), -a, 1e-5f);
}

TEST(ClothDihedral, FlatPairHasZeroAngle)
{
    const Quad flat = {glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f),
                       glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f)};
    EXPECT_NEAR(angleOf(flat), 0.0f, 1e-6f);
}

// ---------------------------------------------------------------------------
// The solvers: one bent pair on each backend. The angle is measured here from
// the face normals, not with computeDihedralAngle, so a solver that drifts from
// the header cannot pass by drifting the measure with it.
// ---------------------------------------------------------------------------

namespace
{

/// A 2x2 cloth's only dihedral pair: the shared edge is the two vertices both
/// triangles use.
struct BentPair
{
    uint32_t wing0 = 0;  ///< Pinned, lifted off the plane to bend the pair
    uint32_t wing1 = 0;  ///< Free: only the solver moves it
    uint32_t edge0 = 0;
    uint32_t edge1 = 0;
};

BentPair findPair(const std::vector<uint32_t>& idx)
{
    BentPair pair;
    std::vector<uint32_t> shared;
    for (int a = 0; a < 3; ++a)
    {
        for (int b = 3; b < 6; ++b)
        {
            if (idx[a] == idx[b])
            {
                shared.push_back(idx[a]);
            }
        }
    }
    pair.edge0 = shared.at(0);
    pair.edge1 = shared.at(1);
    for (int i = 0; i < 6; ++i)
    {
        if (idx[i] != pair.edge0 && idx[i] != pair.edge1)
        {
            (i < 3 ? pair.wing0 : pair.wing1) = idx[i];
        }
    }
    return pair;
}

/// Unsigned angle between the two triangles' face normals (radians).
float foldAngle(const glm::vec3* p, const std::vector<uint32_t>& idx)
{
    auto normal = [&](int t)
    {
        return glm::normalize(glm::cross(p[idx[t + 1]] - p[idx[t]], p[idx[t + 2]] - p[idx[t]]));
    };
    return std::acos(std::clamp(glm::dot(normal(0), normal(3)), -1.0f, 1.0f));
}

/// A flat 2x2 cloth (rest angle 0) with no gravity, no wind and no sleep. A
/// light particle makes the default bending compliance nearly rigid, so no
/// compliance setter is needed (the GPU one does not reach the GPU yet, C-249),
/// and the distance constraints are soft enough that the bending solve is what
/// moves the free wing.
ClothConfig bentPairConfig()
{
    ClothConfig cfg = Testing::clothSmallConfig(2, 2);
    cfg.spacing = 0.1f;
    cfg.particleMass = 0.001f;
    cfg.gravity = glm::vec3(0.0f);
    cfg.sleepThreshold = 0.0f;
    cfg.stretchCompliance = 1.0e6f;
    cfg.shearCompliance = 1.0e6f;
    cfg.bendCompliance = 1.0e6f;
    return cfg;
}

struct FoldResult
{
    float before = 0.0f;    ///< Fold angle before the step (radians)
    float after = 0.0f;     ///< Fold angle after one step
    float wingMove = 0.0f;  ///< How far the free wing moved along y
};

/// Pins the shared edge, lifts wing0 by @p lift (pinned there) so the pair is
/// bent away from its rest angle, steps once, and reports the fold before and
/// after.
FoldResult foldOnce(IClothSolverBackend& sim, float lift)
{
    const BentPair pair = findPair(sim.getIndices());
    sim.setWind(glm::vec3(1.0f, 0.0f, 0.0f), 0.0f);

    const glm::vec3* p = sim.getPositions();
    const glm::vec3 edge0 = p[pair.edge0];
    const glm::vec3 edge1 = p[pair.edge1];
    const glm::vec3 wing0 = p[pair.wing0];
    const float wing1Y = p[pair.wing1].y;
    sim.pinParticle(pair.edge0, edge0);
    sim.pinParticle(pair.edge1, edge1);
    sim.pinParticle(pair.wing0, wing0 + glm::vec3(0.0f, lift, 0.0f));

    FoldResult r;
    r.before = foldAngle(sim.getPositions(), sim.getIndices());
    sim.simulate(1.0f / 60.0f);
    const glm::vec3* q = sim.getPositions();
    r.after = foldAngle(q, sim.getIndices());
    r.wingMove = q[pair.wing1].y - wing1Y;
    return r;
}

constexpr float kLift = 0.02f;  // About 16 degrees of fold at 0.1 m spacing

void expectBothFoldsFlatten(const FoldResult& up, const FoldResult& down)
{
    ASSERT_GT(up.before, 0.1f);
    ASSERT_GT(down.before, 0.1f);
    EXPECT_LT(up.after, 0.5f * up.before)
        << "a fold one way was not moved toward the rest angle (" << up.before
        << " -> " << up.after << " rad)";
    EXPECT_LT(down.after, 0.5f * down.before)
        << "a fold the other way was not moved toward the rest angle (" << down.before
        << " -> " << down.after << " rad)";
    EXPECT_LT(up.wingMove * down.wingMove, 0.0f)
        << "the free wing should move opposite ways for opposite folds (" << up.wingMove
        << ", " << down.wingMove << ")";
}

} // namespace

TEST(ClothDihedralSolve, CpuSolverFlattensAFoldEitherWay)
{
    FoldResult result[2];
    const float lifts[2] = {kLift, -kLift};
    for (int i = 0; i < 2; ++i)
    {
        ClothSimulator sim;
        sim.initialize(bentPairConfig());
        ASSERT_TRUE(sim.isInitialized());
        ASSERT_EQ(sim.getIndices().size(), 6u);
        result[i] = foldOnce(sim, lifts[i]);
    }
    expectBothFoldsFlatten(result[0], result[1]);
}

class GpuClothDihedralSolveTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothDihedralSolveTest, GpuSolverFlattensAFoldEitherWay)
{
    FoldResult result[2];
    const float lifts[2] = {kLift, -kLift};
    for (int i = 0; i < 2; ++i)
    {
        GpuClothSimulator sim;
        sim.setShaderPath(VESTIGE_SHADER_DIR);
        sim.initialize(bentPairConfig(), /*seed=*/0);
        if (!sim.isInitialized() || !sim.hasShaders())
        {
            GTEST_SKIP() << "GPU compute pipeline unavailable";
        }
        ASSERT_EQ(sim.getIndices().size(), 6u);
        result[i] = foldOnce(sim, lifts[i]);
    }
    expectBothFoldsFlatten(result[0], result[1]);
}

// C-249: the GPU dihedral buffer was made without GL_DYNAMIC_STORAGE_BIT, so
// setDihedralBendCompliance raised GL_INVALID_OPERATION and the GPU kept the
// old stiffness while the getter reported the new one. A very soft crease
// must leave the fold as it is, on both backends.
TEST(ClothDihedralSolve, CpuSoftComplianceLeavesAFoldAlone)
{
    ClothSimulator sim;
    sim.initialize(bentPairConfig());
    ASSERT_TRUE(sim.isInitialized());
    sim.setDihedralBendCompliance(1.0e6f);
    const FoldResult r = foldOnce(sim, kLift);
    ASSERT_GT(r.before, 0.1f);
    EXPECT_GT(r.after, 0.9f * r.before);
}

TEST_F(GpuClothDihedralSolveTest, GpuSoftComplianceLeavesAFoldAlone)
{
    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(bentPairConfig(), /*seed=*/0);
    if (!sim.isInitialized() || !sim.hasShaders())
    {
        GTEST_SKIP() << "GPU compute pipeline unavailable";
    }
    while (glGetError() != GL_NO_ERROR)
    {
    }
    sim.setDihedralBendCompliance(1.0e6f);
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR))
        << "the compliance upload was refused";

    const FoldResult r = foldOnce(sim, kLift);
    ASSERT_GT(r.before, 0.1f);
    EXPECT_GT(r.after, 0.9f * r.before) << "the GPU kept the old crease stiffness ("
                                        << r.before << " -> " << r.after << " rad)";
}
