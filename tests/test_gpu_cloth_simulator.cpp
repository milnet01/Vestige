// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gpu_cloth_simulator.cpp
/// @brief CPU-side tests for the Phase 9B GpuClothSimulator skeleton.
///
/// Most tests here exercise no-GL-context paths: default state, polymorphic
/// construction, member setters / getters that don't touch GL. The
/// GL-resident behaviour (SSBO allocation, GL error checks, no-op simulate)
/// is verified by running the engine itself.
///
/// Note: as of the C-full shader-parity work
/// (`tests/gl_test_fixture.h`), the test binary now establishes a hidden
/// GLFW + OpenGL 4.5 core context at process start. Tests that previously
/// asserted "no GL = no crash" semantics for `isSupported()` were rewritten
/// to assert the contract that's actually testable now (`isSupported()`
/// returns true under a live 4.5-core context). The graceful no-context
/// path is exercised by GpuClothSimulator construction in builds where
/// the GL environment fails to initialise — `wasInitialized()` is false
/// in those runs and the assertion flips accordingly.

#include <gtest/gtest.h>

#include "gl_barrier_watch.h"
#include "gl_test_fixture.h"
#include "physics/cloth_solver_backend.h"
#include "physics/cloth_wind_model.h"
#include "physics/gpu_cloth_simulator.h"
#include "renderer/shader.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <vector>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <string>

using namespace Vestige;

namespace
{

/// Phase 10.9 Sh2/Sh3 — read a cloth shader file from the source tree.
/// `VESTIGE_SHADER_DIR` is wired by tests/CMakeLists.txt to
/// `${CMAKE_SOURCE_DIR}/assets/shaders` so the test runs from any cwd.
std::string readShaderSource(const char* basename)
{
    std::filesystem::path p = std::filesystem::path(VESTIGE_SHADER_DIR) / basename;
    std::ifstream in(p);
    EXPECT_TRUE(in.good()) << "Could not open shader file: " << p.string();
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

/// Slice the plane-collider for-loop body out of `cloth_collision.comp.glsl`
/// so the Sh2 parity assertion only inspects that block (the sphere /
/// ground branches legitimately use `collisionMargin`).
std::string collisionShaderPlaneBlock()
{
    const std::string src = readShaderSource("cloth_collision.comp.glsl");
    const auto begin = src.find("// Plane colliders");
    const auto end   = src.find("positions[id].xyz", begin);
    EXPECT_NE(begin, std::string::npos) << "plane-collider block marker missing";
    EXPECT_NE(end,   std::string::npos);
    return src.substr(begin, end - begin);
}

} // namespace

TEST(GpuClothSimulator, DefaultStateMatchesUninitialised)
{
    GpuClothSimulator sim;
    EXPECT_FALSE(sim.isInitialized());
    EXPECT_EQ(sim.getParticleCount(), 0u);
    EXPECT_EQ(sim.getGridWidth(),  0u);
    EXPECT_EQ(sim.getGridHeight(), 0u);
    EXPECT_EQ(sim.getPositions(),  nullptr);
    EXPECT_EQ(sim.getNormals(),    nullptr);
    EXPECT_TRUE(sim.getIndices().empty());
    EXPECT_TRUE(sim.getTexCoords().empty());
}

TEST(GpuClothSimulator, IsSupportedMatchesGlContextAvailability)
{
    // Updated for the C-full shader-parity work (gl_test_fixture.h): the
    // test binary now creates an OpenGL 4.5 core context at process start
    // when the host display permits it. The contract the original test
    // pinned ("no-crash on isSupported() probe without a context") flips
    // depending on whether GLTestEnvironment succeeded — both branches
    // remain non-crashing, which is the underlying invariant.
    if (Vestige::Test::GLTestEnvironment::wasInitialized())
    {
        EXPECT_TRUE(GpuClothSimulator::isSupported())
            << "GL 4.5 core context is live; the SSBO/compute extensions "
               "cloth needs are part of core 4.3+ so this must be true";
    }
    else
    {
        EXPECT_FALSE(GpuClothSimulator::isSupported())
            << "no GL context: probe must gracefully return false, not "
               "crash on glGetIntegerv";
    }
}

// The buffer-binding enum is the C++ half of a contract whose other half is
// each cloth shader's layout(binding = N). Asking the compiled shaders where
// each block sits fails when either half moves without the other, so every
// block of every cloth_*.comp.glsl needs a row here.
class GpuClothBindingTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothBindingTest, ShaderBlockBindingsMatchTheBufferEnum)
{
    using G = GpuClothSimulator;
    struct Block { const char* shader; GLenum iface; const char* name; GLuint binding; };
    const GLenum ssbo = GL_SHADER_STORAGE_BLOCK;
    const Block blocks[] = {
        {"cloth_collision.comp.glsl",       ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_collision.comp.glsl",       ssbo, "PrevPositions",       G::BIND_PREV_POSITIONS},
        {"cloth_collision.comp.glsl",       ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_collision.comp.glsl",       GL_UNIFORM_BLOCK, "Colliders", G::BIND_COLLIDERS_UBO},
        {"cloth_constraints.comp.glsl",     ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_constraints.comp.glsl",     ssbo, "Constraints",         G::BIND_CONSTRAINTS},
        {"cloth_dihedral.comp.glsl",        ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_dihedral.comp.glsl",        ssbo, "DihedralConstraints", G::BIND_DIHEDRALS},
        {"cloth_integrate.comp.glsl",       ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_integrate.comp.glsl",       ssbo, "PrevPositions",       G::BIND_PREV_POSITIONS},
        {"cloth_integrate.comp.glsl",       ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_lra.comp.glsl",             ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_lra.comp.glsl",             ssbo, "Lras",                G::BIND_LRAS},
        {"cloth_normals.comp.glsl",         ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_normals.comp.glsl",         ssbo, "Normals",             G::BIND_NORMALS},
        {"cloth_velocity.comp.glsl",        ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_velocity.comp.glsl",        ssbo, "PrevPositions",       G::BIND_PREV_POSITIONS},
        {"cloth_velocity.comp.glsl",        ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_velocity.comp.glsl",        ssbo, "RestPositions",       G::BIND_REST_POSITIONS},
        {"cloth_velocity.comp.glsl",        ssbo, "VelocityStats",       G::BIND_VELOCITY_STATS},
        {"cloth_velocity_stats.comp.glsl",  ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_velocity_stats.comp.glsl",  ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_velocity_stats.comp.glsl",  ssbo, "VelocityStats",       G::BIND_VELOCITY_STATS},
        {"cloth_wind.comp.glsl",            ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_wind_drag.comp.glsl",       ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_wind_drag.comp.glsl",       ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_wind_drag.comp.glsl",       ssbo, "Triangles",           G::BIND_TRIANGLES},
        {"cloth_wind_drag.comp.glsl",       ssbo, "TriangleTurbulence",  G::BIND_TRIANGLE_TURB},
        {"cloth_wind_fbm.comp.glsl",        ssbo, "Velocities",          G::BIND_VELOCITIES},
        {"cloth_wind_fbm.comp.glsl",        ssbo, "ParticleWindFbm",     G::BIND_PARTICLE_WIND_FBM},
        {"cloth_wind_turbulence.comp.glsl", ssbo, "Positions",           G::BIND_POSITIONS},
        {"cloth_wind_turbulence.comp.glsl", ssbo, "Indices",             G::BIND_INDICES},
        {"cloth_wind_turbulence.comp.glsl", ssbo, "TriangleTurbulence",  G::BIND_TRIANGLE_TURB},
    };

    std::map<std::string, std::unique_ptr<Shader>> programs;
    for (const Block& b : blocks)
    {
        SCOPED_TRACE(std::string(b.shader) + " " + b.name);
        auto& shader = programs[b.shader];
        if (!shader)
        {
            shader = std::make_unique<Shader>();
            ASSERT_TRUE(shader->loadComputeShader(std::string(VESTIGE_SHADER_DIR) + "/" + b.shader));
        }
        const GLuint program = shader->getId();
        const GLuint index = glGetProgramResourceIndex(program, b.iface, b.name);
        ASSERT_NE(index, GL_INVALID_INDEX) << "block renamed, or unused so the compiler dropped it";
        const GLenum prop = GL_BUFFER_BINDING;
        GLint binding = -1;
        glGetProgramResourceiv(program, b.iface, index, 1, &prop, 1, nullptr, &binding);
        EXPECT_EQ(binding, static_cast<GLint>(b.binding));
    }
}

// Two buffers given the same slot would overwrite each other's binding in any
// shader that reads both.
TEST(GpuClothSimulator, BufferBindingEnumValuesAreDistinct)
{
    using G = GpuClothSimulator;
    const GLuint bindings[] = {
        G::BIND_POSITIONS, G::BIND_PREV_POSITIONS, G::BIND_VELOCITIES, G::BIND_COLLIDERS_UBO,
        G::BIND_CONSTRAINTS, G::BIND_DIHEDRALS, G::BIND_NORMALS, G::BIND_INDICES, G::BIND_LRAS,
        G::BIND_TRIANGLES, G::BIND_PARTICLE_WIND_FBM, G::BIND_TRIANGLE_TURB,
        G::BIND_REST_POSITIONS, G::BIND_VELOCITY_STATS,
    };
    for (size_t i = 0; i < std::size(bindings); ++i)
    {
        for (size_t j = i + 1; j < std::size(bindings); ++j)
        {
            EXPECT_NE(bindings[i], bindings[j]) << "enum entries " << i << " and " << j;
        }
    }
}

TEST(GpuClothSimulator, SsboHandlesAreZeroBeforeInit)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getPositionsSSBO(),     0u);
    EXPECT_EQ(sim.getPrevPositionsSSBO(), 0u);
    EXPECT_EQ(sim.getVelocitiesSSBO(),    0u);
    EXPECT_EQ(sim.getNormalsSSBO(),       0u);
    EXPECT_EQ(sim.getIndicesSSBO(),       0u);
}

// -- Step 3 surface --

TEST(GpuClothSimulator, HasShadersDefaultsFalse)
{
    GpuClothSimulator sim;
    EXPECT_FALSE(sim.hasShaders());
}

// -- Step 4 surface --

TEST(GpuClothSimulator, ConstraintCountIsZeroBeforeInit)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getConstraintCount(), 0u);
    EXPECT_EQ(sim.getColourCount(),     0u);
    EXPECT_EQ(sim.getConstraintsSSBO(), 0u);
}

TEST(GpuClothSimulator, SetSubstepsClampsToOne)
{
    GpuClothSimulator sim;
    sim.setSubsteps(0);
    EXPECT_EQ(sim.getSubsteps(), 1) << "substep count must be clamped to >= 1";
    sim.setSubsteps(-3);
    EXPECT_EQ(sim.getSubsteps(), 1);
    sim.setSubsteps(20);
    EXPECT_EQ(sim.getSubsteps(), 20);
}

// Phase 10.9 Cl7: GPU backend must share the CPU simulate() upper bound.
// Pre-Cl7, GPU had no upper cap (only a `if (substeps < 1) substeps = 1`
// lower clamp); CPU silently clamped to 64 inside the per-frame loop.
TEST(GpuClothSimulator, SetSubstepsClampsToMaxSubsteps_Cl7)
{
    GpuClothSimulator sim;
    sim.setSubsteps(MAX_SUBSTEPS + 1000);
    EXPECT_EQ(sim.getSubsteps(), MAX_SUBSTEPS)
        << "GPU substep count must be clamped to MAX_SUBSTEPS to match CPU simulate()";
    sim.setSubsteps(MAX_SUBSTEPS);
    EXPECT_EQ(sim.getSubsteps(), MAX_SUBSTEPS);
}

// The solver-iteration floor follows the convergence mode, as on the CPU
// backend (ClothSolverBackendCl9 tests): 1 with no mode, S + 1 with one.
TEST(GpuClothSimulator, SolverIterationFloorFollowsConvergenceMode)
{
    GpuClothSimulator sim;
    sim.setSolverIterations(0);
    EXPECT_EQ(sim.getSolverIterations(), 1);
    sim.setSolverIterations(9999);
    EXPECT_EQ(sim.getSolverIterations(), MAX_SOLVER_ITERS);

    sim.setSolverIterations(1);
    sim.setConvergenceMode(ClothConvergenceMode::SOR);
    EXPECT_EQ(sim.getSolverIterations(), CLOTH_CHEBYSHEV_DELAY + 1)
        << "enabling a mode bumps the count above the delay S";
    sim.setSolverIterations(1);
    EXPECT_EQ(sim.getSolverIterations(), CLOTH_CHEBYSHEV_DELAY + 1);
    sim.setSolverIterations(8);
    EXPECT_EQ(sim.getSolverIterations(), 8);

    sim.setConvergenceMode(ClothConvergenceMode::None);
    EXPECT_EQ(sim.getSolverIterations(), 8) << "turning the mode off keeps the count";
    sim.setSolverIterations(1);
    EXPECT_EQ(sim.getSolverIterations(), 1);
}

// Phase 10.9 Cl4 — dihedral compliance is now a live runtime knob on the
// GPU backend (mirrors the CPU surface). The SSBO re-upload requires GL
// context; the C++ getter / clamp / mirror-update paths are testable
// headlessly. Visual GPU parity is verified at engine launch.
TEST(GpuClothSimulator, DefaultDihedralComplianceMatchesCpuDefault_Cl4)
{
    // Compared with the CPU backend, not a literal: the contract is parity.
    GpuClothSimulator gpu;
    ClothSimulator cpu;
    EXPECT_FLOAT_EQ(gpu.getDihedralBendCompliance(), cpu.getDihedralBendCompliance());
}

TEST(GpuClothSimulator, SetDihedralComplianceUpdatesGetter_Cl4)
{
    GpuClothSimulator sim;
    sim.setDihedralBendCompliance(0.05f);
    EXPECT_FLOAT_EQ(sim.getDihedralBendCompliance(), 0.05f);
    sim.setDihedralBendCompliance(0.0f);
    EXPECT_FLOAT_EQ(sim.getDihedralBendCompliance(), 0.0f);
}

TEST(GpuClothSimulator, SetDampingUpdatesConfigAndClampsLikeCpu)
{
    // 3D_E-0829: getConfig().damping must follow setDamping, clamped to [0, 1].
    GpuClothSimulator sim;
    sim.setDamping(0.25f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 0.25f);
    sim.setDamping(-1.0f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 0.0f);
    sim.setDamping(5.0f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 1.0f);
}

TEST(GpuClothSimulator, SetDihedralComplianceClampsNegativeToZero_Cl4)
{
    // Mirrors ClothSimulator::setDihedralBendCompliance — negative input
    // would flip the sign of the XPBD restoring force; clamp instead.
    GpuClothSimulator sim;
    sim.setDihedralBendCompliance(-0.5f);
    EXPECT_FLOAT_EQ(sim.getDihedralBendCompliance(), 0.0f);
}

// -- Step 6 surface --

TEST(GpuClothSimulator, DihedralCountAndColoursZeroBeforeInit)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getDihedralCount(),       0u);
    EXPECT_EQ(sim.getDihedralColourCount(), 0u);
    EXPECT_EQ(sim.getDihedralsSSBO(),       0u);
}

// Phase 10.9 Sh4a — triangle SSBO + colour-range upload.
TEST(GpuClothSimulator, TriangleColourCountZeroBeforeInit)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getTriangleColourCount(), 0u);
}

// -- Step 7 surface --

TEST(GpuClothSimulator, ColliderDefaults)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getSphereColliderCount(), 0u);
    EXPECT_EQ(sim.getPlaneColliderCount(),  0u);
    EXPECT_FLOAT_EQ(sim.getCollisionMargin(), 0.015f);
    EXPECT_LT(sim.getGroundPlane(), -100.0f) << "ground default should be far below scene";
}

TEST(GpuClothSimulator, AddSphereColliderIncrementsCount)
{
    GpuClothSimulator sim;
    sim.addSphereCollider(glm::vec3(0.0f, 1.0f, 0.0f), 0.5f);
    EXPECT_EQ(sim.getSphereColliderCount(), 1u);
    sim.addSphereCollider(glm::vec3(2.0f, 0.0f, 0.0f), 1.0f);
    EXPECT_EQ(sim.getSphereColliderCount(), 2u);
}

TEST(GpuClothSimulator, AddSphereColliderRejectsZeroRadius)
{
    GpuClothSimulator sim;
    sim.addSphereCollider(glm::vec3(0.0f), 0.0f);
    sim.addSphereCollider(glm::vec3(0.0f), -1.0f);
    EXPECT_EQ(sim.getSphereColliderCount(), 0u);
}

TEST(GpuClothSimulator, ClearSphereCollidersResetsCount)
{
    GpuClothSimulator sim;
    sim.addSphereCollider(glm::vec3(0.0f), 0.5f);
    sim.addSphereCollider(glm::vec3(1.0f), 0.5f);
    sim.clearSphereColliders();
    EXPECT_EQ(sim.getSphereColliderCount(), 0u);
}

TEST(GpuClothSimulator, AddPlaneColliderRejectsZeroNormal)
{
    GpuClothSimulator sim;
    EXPECT_FALSE(sim.addPlaneCollider(glm::vec3(0.0f), 1.0f));
    EXPECT_EQ(sim.getPlaneColliderCount(), 0u);
    EXPECT_TRUE(sim.addPlaneCollider(glm::vec3(0.0f, 1.0f, 0.0f), 0.0f));
    EXPECT_EQ(sim.getPlaneColliderCount(), 1u);
}

// -- Step 9 surface (pins + LRA, CPU-side state only) --

// -- Phase 10.9 Sh3: Coulomb friction --
//
// CPU `ClothSimulator` exposes static + kinetic friction; pre-Sh3 the GPU
// backend ignored both (no friction in cloth_collision.comp.glsl, no setter
// in IClothSolverBackend, no fields in the Colliders UBO). Sliding particles
// behaved completely differently across backends. These tests pin the C++
// surface — the shader + UBO upload paths are verified at engine launch.

TEST(GpuClothSimulator, FrictionDefaultsMatchCpuBackend_Sh3)
{
    // Default 0.4 / 0.3 picked at the GpuClothSimulator member declaration
    // mirrors `ClothSimulator::m_staticFriction` / `m_kineticFriction`.
    GpuClothSimulator sim;
    EXPECT_FLOAT_EQ(sim.getStaticFriction(),  0.4f);
    EXPECT_FLOAT_EQ(sim.getKineticFriction(), 0.3f);
}

TEST(GpuClothSimulator, SetFrictionUpdatesGetters_Sh3)
{
    GpuClothSimulator sim;
    sim.setFriction(0.6f, 0.5f);
    EXPECT_FLOAT_EQ(sim.getStaticFriction(),  0.6f);
    EXPECT_FLOAT_EQ(sim.getKineticFriction(), 0.5f);
}

TEST(GpuClothSimulator, SetFrictionClampsNegativesToZero_Sh3)
{
    // Negative coefficient would invert the friction direction. Match the
    // CPU clamp at `cloth_simulator.cpp:888-889` so backends agree.
    GpuClothSimulator sim;
    sim.setFriction(-0.1f, -0.2f);
    EXPECT_FLOAT_EQ(sim.getStaticFriction(),  0.0f);
    EXPECT_FLOAT_EQ(sim.getKineticFriction(), 0.0f);
}

TEST(GpuClothSimulator, FrictionSetterIsBackendInterfaceMember_Sh3)
{
    // The interface gets the setter so callers can drive both backends with
    // a single `IClothSolverBackend*`. Pre-Sh3 the GPU backend type-checked
    // because the setter only existed on the concrete CPU class — the
    // ClothComponent inspector silently lost friction control on the GPU
    // backend. Compile-time interface check + value-equality through pointer.
    std::unique_ptr<IClothSolverBackend> backend = std::make_unique<GpuClothSimulator>();
    backend->setFriction(0.7f, 0.6f);
    EXPECT_FLOAT_EQ(backend->getStaticFriction(),  0.7f);
    EXPECT_FLOAT_EQ(backend->getKineticFriction(), 0.6f);
}

TEST(GpuClothSimulator, PinDefaultsAreZero)
{
    GpuClothSimulator sim;
    EXPECT_EQ(sim.getPinnedCount(), 0u);
    EXPECT_EQ(sim.getLraCount(),    0u);
    EXPECT_FALSE(sim.isParticlePinned(0));
}

// Phase 10.9 Slice 18 Ts3: the LRA tests moved to their canonical home
// at `tests/test_cloth_constraint_graph.cpp` — `generateLraConstraints`
// is a `cloth_constraint_graph.h` helper, not a `GpuClothSimulator`
// member. The misplaced suite name `ClothConstraintGraph` inside the
// GPU sim test file caused readers to grep here for graph tests.

// -- Phase 10.9 Sh2: cloth_collision plane-collider parity --
//
// CPU `ClothSimulator::applyCollisions` at `cloth_simulator.cpp:1163-1190`
// pushes plane penetration with `dist < 0` and corrects by `-n * dist` (no
// margin). The CPU comment explicitly says "no margin for planes — injects
// energy, causes drift". Pre-Sh2 the GPU shader added `collisionMargin` to
// the plane penetration (`pen = collisionMargin - signedDist`) which made
// panels drift on flat tabletops. There is no GL test context, so the
// shader source IS the spec for the parity contract — we read the file.

TEST(ClothCollisionShader, PlaneBlockHasNoMarginInPenetration_Sh2)
{
    const std::string planeBlock = collisionShaderPlaneBlock();

    // The classic pre-Sh2 form is `pen = collisionMargin - signedDist`.
    // Reject any reference to `collisionMargin` inside the plane block —
    // sphere + ground branches still use it; planes do not.
    EXPECT_EQ(planeBlock.find("collisionMargin"), std::string::npos)
        << "plane-collider block must not reference collisionMargin "
           "(parity with cloth_simulator.cpp:1163-1166: no margin for planes)";

    // Confirm the canonical post-Sh2 form is present (pin against accidental
    // re-introduction of margin under a different variable name).
    EXPECT_NE(planeBlock.find("signedDist < 0.0"), std::string::npos);
}

// -- Phase 10.9 Sh3: cloth_collision Coulomb friction parity --
//
// CPU `ClothSimulator::applyCollisions` calls `applyFriction(i, n, depth)`
// at every contact (ground / sphere / box / cylinder / plane). Pre-Sh3 the
// GPU shader had no friction term, so sliding particles behaved differently
// across backends. Each contact branch must call the helper. Whether the
// friction actually slows sliding is test_cloth_friction.cpp (3D_E-0875).

TEST(ClothCollisionShader, AppliesFrictionAtGroundSphereAndPlane_Sh3)
{
    const std::string src = readShaderSource("cloth_collision.comp.glsl");

    EXPECT_NE(src.find("void applyFriction"), std::string::npos)
        << "cloth_collision.comp.glsl must define applyFriction(p, prevP, n, depth)";

    // Count how many sites call the helper. Three legitimate branches on
    // the GPU side: ground, sphere loop, plane loop. (Cylinder / box are
    // CPU-only — see `GpuClothSimulator::addCylinderCollider` log-and-drop.)
    size_t callSites = 0;
    size_t pos = 0;
    while ((pos = src.find("applyFriction(p, prevP,", pos)) != std::string::npos)
    {
        ++callSites;
        pos += 1;
    }
    EXPECT_EQ(callSites, 3u)
        << "expected applyFriction(p, prevP, …) at ground + sphere + plane sites; "
           "found " << callSites;
}

TEST(ClothCollisionShader, CollidersUboExposesFrictionCoefficients_Sh3)
{
    // The std140 UBO contract is shared across the C++ packing in
    // `gpu_cloth_simulator.cpp::uploadCollidersIfDirty` and the shader
    // `Colliders` block. Pin the field names so a packing reorder doesn't
    // silently shift the layout.
    const std::string src = readShaderSource("cloth_collision.comp.glsl");
    EXPECT_NE(src.find("float staticFriction"),  std::string::npos);
    EXPECT_NE(src.find("float kineticFriction"), std::string::npos);
}

// -- Phase 10.9 Cl5: reset() / captureRestPositions() rest-snapshot semantics --
//
// Pre-Cl5 the GPU `reset()` re-uploaded the *current* `m_positionMirror`
// instead of an immutable rest snapshot. Two paths mutate the mirror:
// (1) `setPinPosition(i, p)` writes `p` into `m_positionMirror[i]` directly,
// (2) `getPositions()` triggers a SSBO readback that overwrites the mirror
// with the post-simulate state. Either makes `reset()` snap to the latest
// mutation rather than the original grid — exactly the bug the ROADMAP entry
// pins ("Pinned particles currently snap to last-pinned-position, not initial
// grid"). Mirrors the CPU contract at `cloth_simulator.cpp:206 / 720 / 689`:
// `m_initialPositions` is the rest snapshot, captured at init and refreshable
// via `captureRestPositions()`. The GPU stub `captureRestPositions() = {}`
// (header line 95) silently drops the call.
//
// 3D_E-0777 narrowed this: the snapshot governs FREE particles. A pinned
// particle stays pinned and resets to its pin target, as on the CPU.

namespace
{

ClothConfig clothCl5Config(uint32_t w = 4, uint32_t h = 4)
{
    ClothConfig cfg;
    cfg.width            = w;
    cfg.height           = h;
    cfg.spacing          = 1.0f;
    cfg.particleMass     = 1.0f;
    cfg.substeps         = 5;
    cfg.stretchCompliance = 0.0f;
    cfg.shearCompliance   = 0.0001f;
    cfg.bendCompliance    = 0.01f;
    cfg.damping           = 0.01f;
    return cfg;
}

}  // namespace

class GpuClothResetSemantics : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothResetSemantics, ResetKeepsMovedPinAtTargetAndFreesToGrid_Cl5)
{
    // Pin a particle and move it with setPinPosition, then reset. The pin
    // stays pinned at its new target, as on the CPU (3D_E-0777); a free
    // particle goes back to its original grid location, not to whatever the
    // mutable mirror holds (Cl5).
    GpuClothSimulator sim;
    sim.initialize(clothCl5Config());
    ASSERT_TRUE(sim.isInitialized());

    const glm::vec3* posBefore = sim.getPositions();
    ASSERT_NE(posBefore, nullptr);
    const glm::vec3 originalGridPos = posBefore[0];
    const glm::vec3 freeGridPos     = posBefore[1];
    // Sanity: 4x4 grid centred at origin, spacing 1 → particle 0 at (-1.5,0,-1.5).
    ASSERT_FLOAT_EQ(originalGridPos.x, -1.5f);
    ASSERT_FLOAT_EQ(originalGridPos.y,  0.0f);
    ASSERT_FLOAT_EQ(originalGridPos.z, -1.5f);

    const glm::vec3 target(0.0f, 5.0f, 0.0f);
    ASSERT_TRUE(sim.pinParticle(0, originalGridPos));
    sim.setPinPosition(0, target);

    sim.reset();

    EXPECT_TRUE(sim.isParticlePinned(0));
    const glm::vec3* posAfter = sim.getPositions();
    ASSERT_NE(posAfter, nullptr);
    EXPECT_FLOAT_EQ(posAfter[0].x, target.x);
    EXPECT_FLOAT_EQ(posAfter[0].y, target.y);
    EXPECT_FLOAT_EQ(posAfter[0].z, target.z);
    EXPECT_FLOAT_EQ(posAfter[1].x, freeGridPos.x);
    EXPECT_FLOAT_EQ(posAfter[1].y, freeGridPos.y);
    EXPECT_FLOAT_EQ(posAfter[1].z, freeGridPos.z);
}

TEST_F(GpuClothResetSemantics, CaptureRestPositionsRefreshesSnapshotForReset_Cl5)
{
    // After captureRestPositions(), reset() must restore to the captured
    // pose, not the originally-built grid. The particle is unpinned before
    // the reset so it comes back from the snapshot, not from a pin target.
    // Pre-Cl5 the override was `{}`, so captureRestPositions had no effect.
    GpuClothSimulator sim;
    sim.initialize(clothCl5Config());
    ASSERT_TRUE(sim.isInitialized());

    const glm::vec3 capturedPin(2.0f, 1.0f, 3.0f);
    const glm::vec3 laterPin  (9.0f, 9.0f, 9.0f);

    ASSERT_TRUE(sim.pinParticle(0, capturedPin));
    sim.captureRestPositions();   // Pre-Cl5: no-op stub.
    sim.setPinPosition(0, laterPin);
    sim.unpinParticle(0);

    sim.reset();

    const glm::vec3* posAfter = sim.getPositions();
    ASSERT_NE(posAfter, nullptr);
    EXPECT_FLOAT_EQ(posAfter[0].x, capturedPin.x);
    EXPECT_FLOAT_EQ(posAfter[0].y, capturedPin.y);
    EXPECT_FLOAT_EQ(posAfter[0].z, capturedPin.z);
}

// /test-audit 2026-05-17 Ts19-CG2: reset() before initialize() is a
// documented no-op (the implementation guards on `m_initialized`). Pin
// the contract so a regression that drops the guard (and ends up
// dispatching compute shaders against unallocated buffers) is caught at
// test time, not at first user click on a fresh editor scene.
TEST_F(GpuClothResetSemantics, ResetBeforeInitIsNoOp)
{
    GpuClothSimulator sim;
    ASSERT_FALSE(sim.isInitialized());

    while (glGetError() != GL_NO_ERROR) {}  // an earlier test's
    sim.reset();
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR))
        << "reset() wrote to buffers that were never made";

    // Still uninitialised — reset() must not have flipped the flag.
    EXPECT_FALSE(sim.isInitialized());
    EXPECT_EQ(sim.getPositions(), nullptr);
}

TEST_F(GpuClothResetSemantics, ResetThroughBackendInterface_Cl5)
{
    // Same contract as the headline test, exercised through the
    // `IClothSolverBackend*` polymorphic surface — the inspector / cloth
    // component drives backends through this interface, so the rest-pose
    // semantics must hold there too.
    std::unique_ptr<IClothSolverBackend> backend = std::make_unique<GpuClothSimulator>();
    backend->initialize(clothCl5Config());
    ASSERT_TRUE(backend->isInitialized());

    const glm::vec3* posBefore = backend->getPositions();
    ASSERT_NE(posBefore, nullptr);
    const glm::vec3 originalGridPos = posBefore[0];

    const glm::vec3 freeGridPos = posBefore[1];
    const glm::vec3 target(7.0f, 7.0f, 7.0f);

    ASSERT_TRUE(backend->pinParticle(0, originalGridPos));
    backend->setPinPosition(0, target);

    backend->reset();

    EXPECT_TRUE(backend->isParticlePinned(0));
    const glm::vec3* posAfter = backend->getPositions();
    ASSERT_NE(posAfter, nullptr);
    EXPECT_FLOAT_EQ(posAfter[0].x, target.x);
    EXPECT_FLOAT_EQ(posAfter[0].y, target.y);
    EXPECT_FLOAT_EQ(posAfter[0].z, target.z);
    EXPECT_FLOAT_EQ(posAfter[1].x, freeGridPos.x);
    EXPECT_FLOAT_EQ(posAfter[1].y, freeGridPos.y);
    EXPECT_FLOAT_EQ(posAfter[1].z, freeGridPos.z);
}

// ---------------------------------------------------------------------------
// Phase 10.9 Sh4a — per-triangle aerodynamic drag parity test
// ---------------------------------------------------------------------------
//
// Isolates `cloth_wind_drag.comp.glsl`: builds a small vertical-plane cloth,
// colours its triangles with the same `colourTriangleConstraints` the runtime
// uses, uploads the three SSBOs the shader reads (positions w/ invMass,
// velocities, triangles), dispatches the drag shader once per colour, then
// compares the read-back velocities to a CPU reference that replays the
// APPROXIMATE `ClothSimulator::applyWind` math in index order.
//
// Parity is asserted to 1e-5 m/s — ~10 ULPs of FP32 at velocities of order
// 1 m/s, which covers the FP-commutativity-only summation-order differences
// between the CPU's index-order walk and the GPU's colour-bucket-order walk
// (the design doc's §Caveat: cross-run GPU determinism, NOT bit-equality
// with the CPU).

namespace
{

// CPU reference: one APPROXIMATE per-triangle drag pass over `indices`,
// starting from `vel` (mutated in place). Mirrors cloth_simulator.cpp:2008-2052.
void cpuApplyWindApproximate(const std::vector<uint32_t>& indices,
                             const std::vector<glm::vec3>& pos,
                             const std::vector<float>& invMass,
                             const glm::vec3& windVel, float drag, float dt,
                             std::vector<glm::vec3>& vel)
{
    const float dtOver3 = dt / 3.0f;
    const size_t triCount = indices.size() / 3;
    for (size_t ti = 0; ti < triCount; ++ti)
    {
        const uint32_t i0 = indices[ti * 3];
        const uint32_t i1 = indices[ti * 3 + 1];
        const uint32_t i2 = indices[ti * 3 + 2];

        const glm::vec3 vAvg = (vel[i0] + vel[i1] + vel[i2]) / 3.0f;
        const glm::vec3 vRel = windVel - vAvg;

        const glm::vec3 e1 = pos[i1] - pos[i0];
        const glm::vec3 e2 = pos[i2] - pos[i0];
        const glm::vec3 cr = glm::cross(e1, e2);
        const float area2 = glm::length(cr);
        if (area2 < 1e-7f) continue;

        const glm::vec3 normal = cr / area2;
        const float area = area2 * 0.5f;
        const float vDotN = glm::dot(vRel, normal);
        const glm::vec3 force = normal * (0.5f * drag * area * vDotN);
        const glm::vec3 pv = force * dtOver3;

        if (invMass[i0] > 0.0f) vel[i0] += pv * invMass[i0];
        if (invMass[i1] > 0.0f) vel[i1] += pv * invMass[i1];
        if (invMass[i2] > 0.0f) vel[i2] += pv * invMass[i2];
    }
}

}  // namespace

class WindDragParityTest : public ::Vestige::Test::GLTestFixture {};

// Phase 10.9 Sh4a step 4 — after init, the triangle colouring is built so the
// substep loop has `1 + getTriangleColourCount()` velocity-force dispatches
// (one gravity init pass + one per-colour drag pass). A 4x4 grid has 18
// triangles whose chromatic number is small but non-zero.
TEST_F(WindDragParityTest, Sh4a_InitBuildsTriangleColoursForDragDispatch)
{
    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    ClothConfig cfg;
    cfg.width = 4; cfg.height = 4; cfg.spacing = 1.0f; cfg.particleMass = 1.0f;
    cfg.substeps = 1;
    sim.initialize(cfg);
    if (!sim.isInitialized())
    {
        GTEST_SKIP() << "GPU cloth simulator not available";
    }

    // (W-1)*(H-1)*2 = 18 triangles for a 4x4 grid → at least one colour.
    EXPECT_GT(sim.getTriangleColourCount(), 0u);
    EXPECT_LE(sim.getTriangleColourCount(), 8u);

    // A single simulate() must not crash and must leave the sim usable. This
    // exercises the gravity + per-colour drag + integrate + constraint path.
    sim.setWind(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f);
    sim.simulate(1.0f / 60.0f);
    EXPECT_TRUE(sim.isInitialized());
    EXPECT_NE(sim.getPositions(), nullptr);
}

TEST_F(WindDragParityTest, Sh4a_SingleSubstep_PerpendicularWind_MatchesCpuReference)
{
    // Vertical 3x3 cloth in the YZ plane (face normal along X); +X wind blows
    // perpendicular to the face — the strongest-drag configuration, and the
    // one whose response shows up in velocity.x (matching the design's
    // sign(velocity[centre].x) == sign(windDir.x) check). A cloth in the XY
    // plane would feel zero drag from +X wind (wind parallel to the face,
    // dot(vRel, normal) == 0).
    constexpr uint32_t W = 3, H = 3;
    const glm::vec3 WIND{10.0f, 0.0f, 0.0f};
    constexpr float DRAG = 1.0f;
    constexpr float DT   = 0.016f;

    std::vector<glm::vec3> pos(W * H);
    for (uint32_t z = 0; z < H; ++z)
        for (uint32_t x = 0; x < W; ++x)
            pos[z * W + x] = glm::vec3(0.0f, float(z), float(x));

    std::vector<float> invMass(W * H, 1.0f);  // all free

    // NW-SE triangulation, matching the runtime grid index buffer.
    std::vector<uint32_t> indices;
    for (uint32_t z = 0; z + 1 < H; ++z)
        for (uint32_t x = 0; x + 1 < W; ++x)
        {
            const uint32_t i0 = z * W + x, i1 = z * W + (x + 1);
            const uint32_t i2 = (z + 1) * W + x, i3 = (z + 1) * W + (x + 1);
            indices.push_back(i0); indices.push_back(i2); indices.push_back(i1);
            indices.push_back(i1); indices.push_back(i2); indices.push_back(i3);
        }

    // Colour the triangles exactly as the runtime does.
    std::vector<GpuTriangle> tris;
    const auto ranges = colourTriangleConstraints(indices, W * H, tris);
    ASSERT_FALSE(ranges.empty());

    // CPU reference walks the triangles in the SAME colour-bucket order the
    // GPU dispatches them, so it models the GPU's update ordering rather than
    // the original ClothSimulator's index-order Gauss-Seidel. This matters
    // because each triangle's vAvg reads the current vertex velocities: index
    // order and colour order see different intermediate states (vRel = wind -
    // vAvg, so even a small vAvg difference scales by |wind|). Within a colour
    // the triangles are vertex-disjoint, so sequential and parallel give
    // identical results — making the colour-ordered CPU walk an exact oracle
    // for the GPU's per-colour dispatch. (GPU-vs-ClothSimulator full-loop
    // parity, across the differing orders, is Cl1's job at a 1e-3 tolerance.)
    std::vector<uint32_t> colourOrderedIndices;
    colourOrderedIndices.reserve(tris.size() * 3);
    for (const GpuTriangle& t : tris)
    {
        colourOrderedIndices.push_back(t.i0);
        colourOrderedIndices.push_back(t.i1);
        colourOrderedIndices.push_back(t.i2);
    }
    std::vector<glm::vec3> cpuVel(W * H, glm::vec3(0.0f));
    cpuApplyWindApproximate(colourOrderedIndices, pos, invMass, WIND, DRAG, DT, cpuVel);

    const uint32_t centreIdx = 1 * W + 1;
    ASSERT_GT(cpuVel[centreIdx].x, 0.0f)
        << "CPU reference sanity: centre particle must gain +X velocity";

    // Load the shader under test.
    Shader drag;
    const std::string dragPath = std::string(VESTIGE_SHADER_DIR) + "/cloth_wind_drag.comp.glsl";
    ASSERT_TRUE(drag.loadComputeShader(dragPath)) << "Failed to load " << dragPath;

    // Upload SSBOs: positions (xyz + invMass in w), velocities (zero), triangles.
    std::vector<glm::vec4> posBuf(W * H);
    std::vector<glm::vec4> velBuf(W * H, glm::vec4(0.0f));
    for (uint32_t i = 0; i < W * H; ++i)
        posBuf[i] = glm::vec4(pos[i], invMass[i]);

    GLuint posSSBO = 0, velSSBO = 0, triSSBO = 0;
    glCreateBuffers(1, &posSSBO);
    glCreateBuffers(1, &velSSBO);
    glCreateBuffers(1, &triSSBO);
    glNamedBufferStorage(posSSBO, GLsizeiptr(posBuf.size() * sizeof(glm::vec4)), posBuf.data(), 0);
    glNamedBufferStorage(velSSBO, GLsizeiptr(velBuf.size() * sizeof(glm::vec4)), velBuf.data(), GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT);
    glNamedBufferStorage(triSSBO, GLsizeiptr(tris.size() * sizeof(GpuTriangle)), tris.data(), 0);

    drag.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_POSITIONS,  posSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_VELOCITIES, velSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_TRIANGLES,  triSSBO);
    drag.setVec3 ("u_windVelocity", WIND);
    drag.setFloat("u_dragCoeff",    DRAG);
    drag.setFloat("u_deltaTime",    DT);

    // One dispatch per colour — disjoint vertex writes within a colour.
    for (const auto& r : ranges)
    {
        if (r.count == 0) continue;
        drag.setUInt("u_firstTri", r.offset);
        drag.setUInt("u_triCount", r.count);
        glDispatchCompute((r.count + 63u) / 64u, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }

    std::vector<glm::vec4> gpuVel(W * H, glm::vec4(0.0f));
    glGetNamedBufferSubData(velSSBO, 0, GLsizeiptr(gpuVel.size() * sizeof(glm::vec4)), gpuVel.data());

    glDeleteBuffers(1, &posSSBO);
    glDeleteBuffers(1, &velSSBO);
    glDeleteBuffers(1, &triSSBO);

    constexpr float TOL = 1e-5f;
    for (uint32_t i = 0; i < W * H; ++i)
    {
        EXPECT_NEAR(gpuVel[i].x, cpuVel[i].x, TOL) << "velocity.x mismatch at particle " << i;
        EXPECT_NEAR(gpuVel[i].y, cpuVel[i].y, TOL) << "velocity.y mismatch at particle " << i;
        EXPECT_NEAR(gpuVel[i].z, cpuVel[i].z, TOL) << "velocity.z mismatch at particle " << i;
    }
    EXPECT_GT(gpuVel[centreIdx].x, 0.0f)
        << "Centre particle must gain +X velocity from +X wind (sign check)";
}

// ---------------------------------------------------------------------------
// Phase 10.9 Sh4b — FULL-tier wind: per-particle FBM + per-triangle turbulence
// ---------------------------------------------------------------------------

namespace
{

// CPU reference for the FULL drag pass: walks the colour-ordered triangles (so
// it models the GPU dispatch order, like the Sh4a oracle) but scales the wind
// per-triangle by the cached turbulence factor, indexed by origIndex — exactly
// what cloth_wind_drag.comp.glsl does when u_useTurbulence != 0.
void cpuApplyWindFullColourOrder(const std::vector<GpuTriangle>& tris,
                                 const std::vector<glm::vec3>& pos,
                                 const std::vector<float>& invMass,
                                 const glm::vec3& baseWind,
                                 const std::vector<float>& turb,
                                 float drag, float dt,
                                 std::vector<glm::vec3>& vel)
{
    const float dtOver3 = dt / 3.0f;
    for (const GpuTriangle& t : tris)
    {
        const glm::vec3 windVel = baseWind * turb[t.origIndex];
        const glm::vec3 vAvg = (vel[t.i0] + vel[t.i1] + vel[t.i2]) / 3.0f;
        const glm::vec3 vRel = windVel - vAvg;

        const glm::vec3 e1 = pos[t.i1] - pos[t.i0];
        const glm::vec3 e2 = pos[t.i2] - pos[t.i0];
        const glm::vec3 cr = glm::cross(e1, e2);
        const float area2 = glm::length(cr);
        if (area2 < 1e-7f) continue;

        const glm::vec3 normal = cr / area2;
        const float area = area2 * 0.5f;
        const float vDotN = glm::dot(vRel, normal);
        const glm::vec3 force = normal * (0.5f * drag * area * vDotN);
        const glm::vec3 pv = force * dtOver3;

        if (invMass[t.i0] > 0.0f) vel[t.i0] += pv * invMass[t.i0];
        if (invMass[t.i1] > 0.0f) vel[t.i1] += pv * invMass[t.i1];
        if (invMass[t.i2] > 0.0f) vel[t.i2] += pv * invMass[t.i2];
    }
}

}  // namespace

// Step 5 (FBM reaches the shader): cloth_wind_fbm.comp.glsl adds the cached
// per-particle perturbation × dt to each velocity, and ADDS rather than sets.
TEST_F(WindDragParityTest, Sh4b_FbmShaderAddsPerParticlePerturbation)
{
    constexpr uint32_t N = 12;
    constexpr float DT = 0.016f;

    std::vector<glm::vec4> fbm(N), vel(N, glm::vec4(0.0f));
    for (uint32_t i = 0; i < N; ++i)
        fbm[i] = glm::vec4(float(i) * 0.1f, -float(i) * 0.05f, 0.2f, 0.0f);
    vel[0] = glm::vec4(1.0f, 2.0f, 3.0f, 0.0f);  // prove it adds onto existing velocity

    Shader fbmSh;
    const std::string p = std::string(VESTIGE_SHADER_DIR) + "/cloth_wind_fbm.comp.glsl";
    ASSERT_TRUE(fbmSh.loadComputeShader(p)) << "Failed to load " << p;

    GLuint velSSBO = 0, fbmSSBO = 0;
    glCreateBuffers(1, &velSSBO);
    glCreateBuffers(1, &fbmSSBO);
    glNamedBufferStorage(velSSBO, GLsizeiptr(vel.size() * sizeof(glm::vec4)), vel.data(),
                         GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT);
    glNamedBufferStorage(fbmSSBO, GLsizeiptr(fbm.size() * sizeof(glm::vec4)), fbm.data(), 0);

    fbmSh.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_VELOCITIES, velSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_PARTICLE_WIND_FBM, fbmSSBO);
    fbmSh.setUInt("u_particleCount", N);
    fbmSh.setFloat("u_deltaTime", DT);
    glDispatchCompute((N + 63u) / 64u, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    std::vector<glm::vec4> out(N);
    glGetNamedBufferSubData(velSSBO, 0, GLsizeiptr(out.size() * sizeof(glm::vec4)), out.data());
    glDeleteBuffers(1, &velSSBO);
    glDeleteBuffers(1, &fbmSSBO);

    for (uint32_t i = 0; i < N; ++i)
    {
        const glm::vec3 base = (i == 0) ? glm::vec3(1.0f, 2.0f, 3.0f) : glm::vec3(0.0f);
        const glm::vec3 expected = base + glm::vec3(fbm[i]) * DT;
        EXPECT_NEAR(out[i].x, expected.x, 1e-6f) << "i=" << i;
        EXPECT_NEAR(out[i].y, expected.y, 1e-6f) << "i=" << i;
        EXPECT_NEAR(out[i].z, expected.z, 1e-6f) << "i=" << i;
    }
}

// Steps 5+7 (FULL drag path): with u_useTurbulence=1 the drag shader scales the
// wind per-triangle by triangleTurbulence[origIndex], matching the colour-order
// CPU oracle within 1e-5, and producing a different result from the uniform
// (APPROXIMATE) pass — proving the turbulence data reaches the shader.
TEST_F(WindDragParityTest, Sh4b_FullDragScalesByTurbulence_MatchesOracleAndDiffersFromApprox)
{
    constexpr uint32_t W = 3, H = 3;
    const glm::vec3 WIND{10.0f, 0.0f, 0.0f};
    constexpr float DRAG = 1.0f;
    constexpr float DT   = 0.016f;

    // Vertical YZ-plane cloth (face normal along X), perpendicular +X wind.
    std::vector<glm::vec3> pos(W * H);
    for (uint32_t z = 0; z < H; ++z)
        for (uint32_t x = 0; x < W; ++x)
            pos[z * W + x] = glm::vec3(0.0f, float(z), float(x));
    std::vector<float> invMass(W * H, 1.0f);

    std::vector<uint32_t> indices;
    for (uint32_t z = 0; z + 1 < H; ++z)
        for (uint32_t x = 0; x + 1 < W; ++x)
        {
            const uint32_t i0 = z * W + x, i1 = z * W + (x + 1);
            const uint32_t i2 = (z + 1) * W + x, i3 = (z + 1) * W + (x + 1);
            indices.push_back(i0); indices.push_back(i2); indices.push_back(i1);
            indices.push_back(i1); indices.push_back(i2); indices.push_back(i3);
        }

    std::vector<GpuTriangle> tris;
    const auto ranges = colourTriangleConstraints(indices, W * H, tris);
    ASSERT_FALSE(ranges.empty());

    // Non-uniform per-original-triangle turbulence in [0.5, 1.5].
    const size_t triCount = indices.size() / 3;
    std::vector<float> turb(triCount);
    for (size_t ti = 0; ti < triCount; ++ti)
        turb[ti] = 0.5f + (float(ti) / float(triCount));  // distinct, all != 1 in general

    // Colour-ordered index list for the APPROXIMATE (uniform) oracle.
    std::vector<uint32_t> colourOrderedIndices;
    for (const GpuTriangle& t : tris)
    {
        colourOrderedIndices.push_back(t.i0);
        colourOrderedIndices.push_back(t.i1);
        colourOrderedIndices.push_back(t.i2);
    }

    std::vector<glm::vec3> cpuFull(W * H, glm::vec3(0.0f));
    cpuApplyWindFullColourOrder(tris, pos, invMass, WIND, turb, DRAG, DT, cpuFull);
    std::vector<glm::vec3> cpuApprox(W * H, glm::vec3(0.0f));
    cpuApplyWindApproximate(colourOrderedIndices, pos, invMass, WIND, DRAG, DT, cpuApprox);

    Shader drag;
    const std::string dragPath = std::string(VESTIGE_SHADER_DIR) + "/cloth_wind_drag.comp.glsl";
    ASSERT_TRUE(drag.loadComputeShader(dragPath)) << "Failed to load " << dragPath;

    std::vector<glm::vec4> posBuf(W * H), velBuf(W * H, glm::vec4(0.0f));
    for (uint32_t i = 0; i < W * H; ++i) posBuf[i] = glm::vec4(pos[i], invMass[i]);

    GLuint posSSBO = 0, velSSBO = 0, triSSBO = 0, turbSSBO = 0;
    glCreateBuffers(1, &posSSBO);
    glCreateBuffers(1, &velSSBO);
    glCreateBuffers(1, &triSSBO);
    glCreateBuffers(1, &turbSSBO);
    glNamedBufferStorage(posSSBO, GLsizeiptr(posBuf.size() * sizeof(glm::vec4)), posBuf.data(), 0);
    glNamedBufferStorage(velSSBO, GLsizeiptr(velBuf.size() * sizeof(glm::vec4)), velBuf.data(),
                         GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT);
    glNamedBufferStorage(triSSBO, GLsizeiptr(tris.size() * sizeof(GpuTriangle)), tris.data(), 0);
    glNamedBufferStorage(turbSSBO, GLsizeiptr(turb.size() * sizeof(float)), turb.data(), 0);

    drag.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_POSITIONS, posSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_VELOCITIES, velSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_TRIANGLES, triSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, GpuClothSimulator::BIND_TRIANGLE_TURB, turbSSBO);
    drag.setVec3 ("u_windVelocity", WIND);
    drag.setFloat("u_dragCoeff", DRAG);
    drag.setFloat("u_deltaTime", DT);
    drag.setUInt ("u_useTurbulence", 1u);
    for (const auto& r : ranges)
    {
        if (r.count == 0) continue;
        drag.setUInt("u_firstTri", r.offset);
        drag.setUInt("u_triCount", r.count);
        glDispatchCompute((r.count + 63u) / 64u, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }

    std::vector<glm::vec4> gpuVel(W * H, glm::vec4(0.0f));
    glGetNamedBufferSubData(velSSBO, 0, GLsizeiptr(gpuVel.size() * sizeof(glm::vec4)), gpuVel.data());
    glDeleteBuffers(1, &posSSBO);
    glDeleteBuffers(1, &velSSBO);
    glDeleteBuffers(1, &triSSBO);
    glDeleteBuffers(1, &turbSSBO);

    constexpr float TOL = 1e-5f;
    bool differsFromApprox = false;
    for (uint32_t i = 0; i < W * H; ++i)
    {
        EXPECT_NEAR(gpuVel[i].x, cpuFull[i].x, TOL) << "FULL velocity.x mismatch at " << i;
        EXPECT_NEAR(gpuVel[i].y, cpuFull[i].y, TOL) << "FULL velocity.y mismatch at " << i;
        EXPECT_NEAR(gpuVel[i].z, cpuFull[i].z, TOL) << "FULL velocity.z mismatch at " << i;
        if (std::abs(gpuVel[i].x - cpuApprox[i].x) > 1e-3f) differsFromApprox = true;
    }
    EXPECT_TRUE(differsFromApprox)
        << "FULL turbulence must change the result vs uniform APPROXIMATE wind";
}

// Step 7 (tier gating, end-to-end through simulate()): three identical GPU
// cloths (same seed/config) that differ only in wind. Driven through the
// opening calm period (in long frames, to keep the test short) into a gust,
// this pins two contracts via the *full*
// substep pipeline (not just the isolated shaders above):
//   (a) SIMPLE applies no wind — a SIMPLE cloth given strong wind tracks a
//       zero-strength cloth particle-for-particle (the dispatch is gated off);
//   (b) FULL applies wind — a FULL cloth diverges from the SIMPLE one once the
//       gust ramps (FBM perturbs every free particle regardless of orientation).
TEST_F(WindDragParityTest, Sh4b_TierGating_SimpleIgnoresWind_FullAppliesIt)
{
    ClothConfig cfg;
    cfg.width = 6; cfg.height = 6; cfg.spacing = 0.2f; cfg.particleMass = 0.05f;
    cfg.substeps = 8;

    auto build = [&](ClothWindQuality q, float strength) -> std::unique_ptr<GpuClothSimulator>
    {
        auto sim = std::make_unique<GpuClothSimulator>();
        sim->setShaderPath(VESTIGE_SHADER_DIR);
        sim->initialize(cfg, /*seed=*/11);
        if (!sim->isInitialized() || !sim->hasShaders()) return sim;
        for (uint32_t x = 0; x < cfg.width; ++x)  // pin the top grid row
        {
            const uint32_t top = (cfg.height - 1) * cfg.width + x;
            sim->pinParticle(top, sim->getPositions()[top]);
        }
        sim->setWind(glm::vec3(1.0f, 0.0f, 0.5f), strength);
        sim->setWindQuality(q);
        return sim;
    };

    auto simZero   = build(ClothWindQuality::SIMPLE, 0.0f);  // no wind at all
    auto simSimple = build(ClothWindQuality::SIMPLE, 8.0f);  // wind set but tier ignores it
    auto simFull   = build(ClothWindQuality::FULL,   8.0f);  // wind applied
    if (!simZero->isInitialized() || !simZero->hasShaders())
        GTEST_SKIP() << "GPU cloth pipeline not available";

    // Sample the mean FULL-vs-SIMPLE divergence periodically and keep the peak:
    // the gust ramps then subsides over the run, so the final frame may catch a
    // calm phase. The peak captures the gust moment regardless of phase.
    // SIMPLE-vs-zero is gust-independent (both apply no wind) so its running max
    // is meaningful at any sample.
    const uint32_t pc = simFull->getParticleCount();
    float maxSimpleVsZero = 0.0f, peakMeanFullVsSimple = 0.0f;
    auto sampleDivergence = [&]()
    {
        const glm::vec3* pz = simZero->getPositions();
        const glm::vec3* ps = simSimple->getPositions();
        const glm::vec3* pf = simFull->getPositions();
        float sumFullVsSimple = 0.0f;
        uint32_t freeCount = 0;
        for (uint32_t i = 0; i < pc; ++i)
        {
            if (simFull->isParticlePinned(i)) continue;
            maxSimpleVsZero = std::max(maxSimpleVsZero, glm::length(ps[i] - pz[i]));
            sumFullVsSimple += glm::length(pf[i] - ps[i]);
            ++freeCount;
        }
        if (freeCount > 0)
            peakMeanFullVsSimple = std::max(peakMeanFullVsSimple,
                                            sumFullVsSimple / float(freeCount));
    };

    // A CPU wind model with the cloths' seed, fed the same frame times, runs
    // the same gust clock and says when the opening calm ends.
    ClothWindModel clock;
    clock.setWind(glm::vec3(1.0f, 0.0f, 0.5f), 8.0f);
    clock.seedAndInit(11);
    auto stepAll = [&](float dt)
    {
        simZero->simulate(dt);
        simSimple->simulate(dt);
        simFull->simulate(dt);
        clock.advance(dt);
    };

    // Cross the 3-5 s calm in 0.1 s frames, stopping before the frame the
    // first gust would start in. No wind blows there, but the FULL cloth's
    // air drag already acts, so FULL drifts a little from SIMPLE.
    constexpr float kCalmFrame = 0.1f;
    for (int f = 0; f < 60; ++f)
    {
        ClothWindModel ahead = clock;
        ahead.advance(kCalmFrame);
        if (ahead.gustCurrent() > 0.0f) break;
        stepAll(kCalmFrame);
        if (f % 10 == 0) sampleDivergence();
    }
    ASSERT_EQ(clock.gustCurrent(), 0.0f);
    sampleDivergence();
    const float driftBeforeGust = peakMeanFullVsSimple;

    // Then one second at 60 Hz into the gust.
    int gustFrames = 0;
    for (int f = 0; f < 120 && gustFrames < 60; ++f)
    {
        stepAll(1.0f / 60.0f);
        if (clock.gustCurrent() > 0.0f) ++gustFrames;
        if (f % 20 == 0) sampleDivergence();
    }
    sampleDivergence();
    ASSERT_EQ(gustFrames, 60) << "fixture: the wind clock never reached a gust";

    // (a) SIMPLE + wind is identical to no wind (GPU is cross-run deterministic;
    //     allow a hair of FP tolerance).
    EXPECT_LT(maxSimpleVsZero, 1e-3f) << "SIMPLE tier must ignore the wind it is given";
    // (b) The gust drives FULL away from SIMPLE: about 0.08 m of mean
    //     divergence after one second of gust on this cloth and seed, against
    //     under 0.01 m of drag drift before it.
    EXPECT_GT(peakMeanFullVsSimple, driftBeforeGust + 0.02f)
        << "FULL tier must move the cloth via wind after a gust";
}

// =============================================================================
// Pin edits after simulate() keep the simulated shape (3D_E-0752)
// =============================================================================
// pinParticle / unpinParticle / setPinPosition edit the CPU position mirror,
// and the next simulate() re-uploads the whole positions buffer from it. The
// mirror is refreshed only when someone reads positions back, so a pin edit
// made after simulate() with no read in between re-uploaded a stale mirror and
// snapped the cloth back to its last-read shape — here, the flat start grid:
// by one frame in game (the renderer reads each frame), all the way when
// stepped headless.
class GpuClothPinEditTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothPinEditTest, UnpinAfterSimulateKeepsTheDrapedShape)
{
    ClothConfig cfg;
    cfg.width = 12;
    cfg.height = 12;
    cfg.spacing = 0.1f;
    cfg.particleMass = 1.0f;
    cfg.substeps = 10;
    cfg.stretchCompliance = 0.0f;
    cfg.shearCompliance = 0.0001f;
    cfg.bendCompliance = 0.01f;
    cfg.damping = 0.01f;

    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(cfg, /*seed=*/0);
    if (!sim.isInitialized() || !sim.hasShaders())
        GTEST_SKIP() << "GPU cloth compute pipeline not available in this environment";
    sim.setWindQuality(ClothWindQuality::SIMPLE);  // No wind: the drape alone.

    const glm::vec3* p = sim.getPositions();
    const uint32_t corners[4] = {0, 11, 132, 143};
    for (uint32_t idx : corners)
        sim.pinParticle(idx, p[idx]);

    for (int f = 0; f < 120; ++f)  // 2 s: settle into a ~0.18 m drape.
        sim.simulate(1.0f / 60.0f);

    // No getPositions() here — that read is what used to hide the bug.
    sim.unpinParticle(0);
    sim.simulate(1.0f / 60.0f);

    const glm::vec3* q = sim.getPositions();
    float minY = 0.0f;
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
        minY = std::min(minY, q[i].y);
    EXPECT_LT(minY, -0.1f)
        << "after unpinning, the cloth's lowest point is " << minY
        << " m: it snapped back toward the flat start grid instead of keeping "
           "its ~0.18 m drape.";
}

// 3D_E-0874 — the GPU backend takes the CPU backend's grid cap (256 a
// side) and reports the grid it built.
class GpuClothGridCap : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothGridCap, GridIsCappedLikeTheCpuBackend_0874)
{
    ClothConfig config;
    config.width = 300;
    config.height = 3;
    config.spacing = 0.1f;

    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(config, /*seed=*/0);
    if (!sim.isInitialized())
    {
        GTEST_SKIP() << "GPU cloth compute pipeline not available";
    }
    EXPECT_EQ(sim.getGridWidth(), 256u);
    EXPECT_EQ(sim.getParticleCount(), 256u * 3u);
    EXPECT_EQ(sim.getConfig().width, 256u);
}

// 3D_E-1229 — simulate() never waits for GPU work. It used to wait for
// everything queued before it: reading the sleep check's sums back at the end
// of a step, the previous frame's sums, and in the default FULL wind tier the
// positions at the start. So a fence behind unrelated GPU work queued before
// simulate() must still be unsignalled when it returns. Software GL runs each
// compute dispatch to completion before it returns, so there is nothing in
// flight to observe there.
class GpuClothSleepReadbackTest : public ::Vestige::Test::GLTestFixture
{
protected:
    /// A 128x128 drape in blowing FULL wind, one frame stepped and finished.
    /// False when the test must skip.
    bool buildLoadedCloth(GpuClothSimulator& sim, std::string& whySkip)
    {
        const char* rendererName = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const std::string renderer = rendererName ? rendererName : "";
        if (renderer.find("llvmpipe") != std::string::npos ||
            renderer.find("softpipe") != std::string::npos)
        {
            whySkip = "software GL (" + renderer + ") has no GPU work in flight";
            return false;
        }
        ClothConfig cfg;
        cfg.width = 128;
        cfg.height = 128;
        cfg.spacing = 0.02f;
        EXPECT_GT(cfg.sleepThreshold, 0.0f) << "fixture: the sleep check must be on";
        sim.setShaderPath(VESTIGE_SHADER_DIR);
        sim.initialize(cfg, /*seed=*/0);
        if (!sim.isInitialized() || !sim.hasShaders())
        {
            whySkip = "GPU cloth compute pipeline not available in this environment";
            return false;
        }
        sim.setSolverIterations(4);  // A frame of GPU work longer than a call.
        for (uint32_t x = 0; x < cfg.width; ++x)
            sim.pinParticle(x, sim.getPositions()[x]);
        sim.setWindQuality(ClothWindQuality::FULL);  // The default tier, blowing.
        sim.setWind(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f);
        sim.simulate(1.0f / 60.0f);
        glFinish();  // An older frame, finished, as in a running game.
        return true;
    }

    /// Unrelated GPU work queued ahead, as a frame's rendering is: tens of
    /// milliseconds, far longer than two simulate() calls take on the CPU even
    /// under ASan. Returns a fence behind it.
    static GLsync queueUnrelatedGpuWork(GlBuffer& load)
    {
        load.create();
        glNamedBufferStorage(load, GLsizeiptr(64) << 20, nullptr, 0);
        for (int i = 0; i < 160; ++i)
            glClearNamedBufferData(load, GL_R32F, GL_RED, GL_FLOAT, nullptr);
        GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();
        return fence;
    }

    static void expectStillQueued(GLsync queuedBefore)
    {
        const GLenum state = glClientWaitSync(queuedBefore, 0, 0);
        glDeleteSync(queuedBefore);
        glFinish();
        EXPECT_EQ(state, static_cast<GLenum>(GL_TIMEOUT_EXPIRED))
            << "simulate() waited for GPU work queued before it (fence state 0x"
            << std::hex << state << ")";
    }
};

TEST_F(GpuClothSleepReadbackTest, SimulateReturnsWhileItsGpuWorkRuns_1229)
{
    GpuClothSimulator sim;
    std::string whySkip;
    if (!buildLoadedCloth(sim, whySkip))
        GTEST_SKIP() << whySkip;
    GlBuffer load;
    GLsync queuedBefore = queueUnrelatedGpuWork(load);
    sim.simulate(1.0f / 60.0f);
    expectStillQueued(queuedBefore);
}

// A GPU-bound game has frames in flight: the frame before is still queued when
// the next simulate() starts, and that one must not wait for it either.
TEST_F(GpuClothSleepReadbackTest, SimulateDoesNotWaitForTheFrameBefore_1229)
{
    GpuClothSimulator sim;
    std::string whySkip;
    if (!buildLoadedCloth(sim, whySkip))
        GTEST_SKIP() << whySkip;
    GlBuffer load;
    GLsync queuedBefore = queueUnrelatedGpuWork(load);
    sim.simulate(1.0f / 60.0f);
    sim.simulate(1.0f / 60.0f);  // The frame before is still behind the load.
    expectStillQueued(queuedBefore);
}

// 3D_E-1501: the sleep check judged the speed sums as soon as the GPU had them,
// so equal cloths, still moving a little, stopped at different places. Only a
// real graphics card shows that fault: software GL has finished each frame's
// work when simulate() returns, so there the test passes either way.
TEST_F(GpuClothSleepReadbackTest, ItFallsAsleepAtTheSameFrameHoweverFarBehindTheGpuIs_1501)
{
    struct Sleep
    {
        int frame = -1;
        std::vector<glm::vec3> positions;
    };
    const auto settle = [](bool gpuKeepsUp)
    {
        Sleep sleep;
        ClothConfig cfg;
        cfg.width = 6;
        cfg.height = 6;
        cfg.spacing = 0.2f;
        cfg.particleMass = 0.05f;
        GpuClothSimulator sim;
        sim.setShaderPath(VESTIGE_SHADER_DIR);
        sim.initialize(cfg, /*seed=*/11);
        if (!sim.isInitialized() || !sim.hasShaders())
        {
            return sleep;
        }
        for (uint32_t x = 0; x < cfg.width; ++x)
        {
            sim.pinParticle(x, sim.getPositions()[x]);
        }
        GlBuffer load;
        load.create();
        glNamedBufferStorage(load, GLsizeiptr(64) << 20, nullptr, 0);
        for (int frame = 0; frame < 900 && !sim.isSleeping(); ++frame)
        {
            for (int i = 0; !gpuKeepsUp && i < 8; ++i)
            {
                glClearNamedBufferData(load, GL_R32F, GL_RED, GL_FLOAT, nullptr);
            }
            sim.simulate(1.0f / 60.0f);
            if (gpuKeepsUp)
            {
                glFinish();
            }
            sleep.frame = frame;
        }
        EXPECT_TRUE(sim.isSleeping());
        sleep.positions.assign(sim.getPositions(), sim.getPositions() + sim.getParticleCount());
        return sleep;
    };

    const Sleep prompt = settle(true);
    if (prompt.frame < 0)
        GTEST_SKIP() << "GPU cloth compute pipeline not available in this environment";
    const Sleep late = settle(false);
    EXPECT_EQ(prompt.frame, late.frame);
    float apart = 0.0f;
    for (size_t i = 0; i < prompt.positions.size(); ++i)
    {
        apart = std::max(apart, glm::distance(prompt.positions[i], late.positions[i]));
    }
    EXPECT_LT(apart, 1e-5f);
}

// 3D_E-1229 — the FULL tier's per-triangle turbulence is computed on the GPU
// (cloth_wind_turbulence.comp.glsl); ClothWindModel keeps the CPU twin. The
// noise hashes the floats' bits, so the twins must round every step alike: both
// work from the vertex sum and use only adds, which GLSL (`precise`) and C++
// round correctly. Irregular positions
// make that rounding matter; the factors must agree bit for bit.
class GpuClothWindTurbulenceParity : public ::Vestige::Test::GLTestFixture {};

TEST_F(GpuClothWindTurbulenceParity, GpuTurbulenceMatchesTheCpuWindModel_1229)
{
    constexpr uint32_t W = 16, H = 12;
    constexpr float DT = 1.0f / 60.0f;
    const glm::vec3 windDir(1.0f, 0.0f, 0.0f);
    constexpr float WIND = 5.0f;

    ClothConfig cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.spacing = 0.1f;

    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(cfg, /*seed=*/0);
    if (!sim.isInitialized() || !sim.hasShaders())
        GTEST_SKIP() << "GPU cloth compute pipeline not available in this environment";
    sim.setWindQuality(ClothWindQuality::FULL);
    sim.setWind(windDir, WIND);

    // Every particle pinned at a seeded random point, so the frame-start
    // positions are known exactly on both sides.
    std::mt19937 rng(1229u);
    std::uniform_real_distribution<float> coord(-2.0f, 2.0f);
    std::vector<glm::vec3> pos(W * H);
    for (uint32_t i = 0; i < W * H; ++i)
    {
        pos[i] = glm::vec3(coord(rng), coord(rng), coord(rng));
        sim.pinParticle(i, pos[i]);
    }
    sim.simulate(DT);

    const std::vector<uint32_t>& indices = sim.getIndices();
    const size_t triCount = indices.size() / 3;
    std::vector<float> gpuTurb(triCount, -1.0f);
    glGetNamedBufferSubData(sim.getTriangleTurbulenceSSBO(), 0,
                            GLsizeiptr(triCount * sizeof(float)), gpuTurb.data());

    ClothWindModel cpu;
    cpu.seedAndInit(0);
    cpu.setWind(windDir, WIND);
    cpu.setWindQuality(ClothWindQuality::FULL);
    cpu.advance(DT);
    cpu.precompute(W, H, pos, std::vector<float>(W * H, 0.0f), indices);
    const std::vector<float>& cpuTurb = cpu.triangleTurbulence();
    ASSERT_EQ(cpuTurb.size(), triCount);

    size_t mismatches = 0;
    size_t first = triCount;
    for (size_t ti = 0; ti < triCount; ++ti)
    {
        if (gpuTurb[ti] != cpuTurb[ti])
        {
            ++mismatches;
            first = std::min(first, ti);
        }
    }
    EXPECT_EQ(mismatches, 0u)
        << mismatches << " of " << triCount << " triangles differ; the first, " << first
        << ", is " << (first < triCount ? gpuTurb[first] : 0.0f) << " on the GPU and "
        << (first < triCount ? cpuTurb[first] : 0.0f) << " on the CPU";
}

// ---------------------------------------------------------------------------
// Review 2026-12-03 (C-248, C-475, C-485, C-486)
// ---------------------------------------------------------------------------

namespace
{

ClothConfig smallGpuConfig()
{
    ClothConfig cfg;
    cfg.width = 8;
    cfg.height = 8;
    cfg.spacing = 0.1f;
    cfg.particleMass = 0.01f;
    cfg.substeps = 5;
    cfg.sleepThreshold = 0.0f;
    return cfg;
}

} // namespace

class GpuClothConfigGuards : public ::Vestige::Test::GLTestFixture {};

// C-248: initialize floored the substep count at 1 but never capped it, so a
// config could make each frame loop thousands of times (SECURITY's cap is 64).
TEST_F(GpuClothConfigGuards, InitializeCapsSubstepsAtMax)
{
    ClothConfig cfg = smallGpuConfig();
    cfg.substeps = 1000;
    GpuClothSimulator sim;
    sim.initialize(cfg, 0);
    ASSERT_TRUE(sim.isInitialized());
    EXPECT_EQ(sim.getSubsteps(), MAX_SUBSTEPS);
    EXPECT_EQ(sim.getConfig().substeps, MAX_SUBSTEPS)
        << "the config still reports the uncapped count";
}

// C-475: as on the CPU, a negative compliance from the config clamps to zero.
TEST_F(GpuClothConfigGuards, NegativeConfigComplianceIsClampedToZero)
{
    ClothConfig cfg = smallGpuConfig();
    cfg.stretchCompliance = -1.0f;
    cfg.shearCompliance = -2.0f;
    cfg.bendCompliance = -3.0f;
    GpuClothSimulator sim;
    sim.initialize(cfg, 0);
    ASSERT_TRUE(sim.isInitialized());
    EXPECT_EQ(sim.getConfig().stretchCompliance, 0.0f);
    EXPECT_EQ(sim.getConfig().shearCompliance, 0.0f);
    EXPECT_EQ(sim.getConfig().bendCompliance, 0.0f);
}

// C-475: as on the CPU, a non-finite compliance refuses the config.
TEST_F(GpuClothConfigGuards, NonFiniteConfigComplianceRefusesInitialization)
{
    const float bad[] = {std::numeric_limits<float>::quiet_NaN(),
                         std::numeric_limits<float>::infinity()};
    for (int field = 0; field < 3; ++field)
    {
        for (float value : bad)
        {
            ClothConfig cfg = smallGpuConfig();
            float* target[] = {&cfg.stretchCompliance, &cfg.shearCompliance, &cfg.bendCompliance};
            *target[field] = value;
            GpuClothSimulator sim;
            sim.initialize(cfg, 0);
            EXPECT_FALSE(sim.isInitialized()) << "field " << field << " = " << value;
        }
    }
}

class GpuClothLraRebuild : public ::Vestige::Test::GLTestFixture {};

// C-485: rebuildLRA read the CPU copy of the positions without fetching it
// from the GPU, so after simulate() with no read in between it built the
// tethers from where the cloth used to be.
TEST_F(GpuClothLraRebuild, RebuildUsesTheCurrentPositions)
{
    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(smallGpuConfig(), 0);
    if (!sim.isInitialized() || !sim.hasShaders())
    {
        GTEST_SKIP() << "GPU compute pipeline unavailable";
    }
    // Pin the two ends of the first row closer together than the row is
    // long, so the cloth hangs folded and its particles' distances to the
    // pins change. No tethers yet: with tethers the rest-pose blend would
    // hold the cloth flat.
    std::vector<glm::vec3> flat(sim.getPositions(), sim.getPositions() + 64);
    flat[7] = flat[0] + glm::vec3(0.3f, 0.0f, 0.0f);  // Where the second pin goes
    sim.pinParticle(0, flat[0]);
    sim.pinParticle(7, flat[7]);
    for (int frame = 0; frame < 120; ++frame)
    {
        sim.simulate(1.0f / 60.0f);
    }
    sim.rebuildLRA();  // No position read since the last simulate().

    const glm::vec3* p = sim.getPositions();
    const auto& lras = sim.getLraConstraints();
    ASSERT_EQ(lras.size(), 62u);
    float moved = 0.0f;  // How far the tethers' true lengths are from the flat ones
    float worst = 0.0f;
    for (const GpuLraConstraint& lra : lras)
    {
        const float now = glm::length(p[lra.particleIndex] - p[lra.pinIndex]);
        const float before = glm::length(flat[lra.particleIndex] - flat[lra.pinIndex]);
        moved = std::max(moved, std::abs(before - now));
        worst = std::max(worst, std::abs(lra.maxDistance - now));
    }
    ASSERT_GT(moved, 0.05f) << "the cloth did not fold";
    EXPECT_LT(worst, 1e-3f) << "a tether was built from stale positions";
}

class GpuClothBufferUpdates : public ::Vestige::Test::GLTestFixture {};

// 3D_E-1505: a strict driver may give an upload or read-back stale data unless
// a barrier after the dispatch names buffer updates. Sleeping is off because
// the sleep check brings a barrier of its own.
TEST_F(GpuClothBufferUpdates, EveryReadBackAndUploadFollowsItsBarrier)
{
    ClothConfig cfg = smallGpuConfig();
    cfg.sleepThreshold = 0.0f;
    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    sim.initialize(cfg, 0);
    if (!sim.isInitialized() || !sim.hasShaders())
    {
        GTEST_SKIP() << "GPU compute pipeline unavailable";
    }

    const Vestige::Test::ScopedBufferUpdateBarrierWatch watch;
    sim.simulate(1.0f / 60.0f);
    sim.getPositions();
    EXPECT_EQ(watch.unguarded(), 0) << "reading the positions after simulate";
    sim.syncBuffersOnly();
    sim.getNormals();
    EXPECT_EQ(watch.unguarded(), 0) << "reading the normals after syncBuffersOnly";
    sim.simulate(1.0f / 60.0f);
    sim.pinParticle(0, glm::vec3(0.0f, 1.0f, 0.0f));
    sim.simulate(1.0f / 60.0f);
    EXPECT_EQ(watch.unguarded(), 0) << "uploading a new pin after simulate";
    sim.reset();
    EXPECT_EQ(watch.unguarded(), 0) << "uploading the start pose after simulate";
}

class GpuClothDebugGroups : public ::Vestige::Test::GLTestFixture {};

// C-486 (spec.md, profiler markers): each compute pass sits in a
// "ClothCompute::<phase>" debug group, so a RenderDoc capture names them.
TEST_F(GpuClothDebugGroups, ComputePassesAreLabelled)
{
    GpuClothSimulator sim;
    sim.setShaderPath(VESTIGE_SHADER_DIR);
    ClothConfig cfg = smallGpuConfig();
    sim.initialize(cfg, 0);
    if (!sim.isInitialized() || !sim.hasShaders())
    {
        GTEST_SKIP() << "GPU compute pipeline unavailable";
    }
    sim.pinParticle(0, sim.getPositions()[0]);
    sim.rebuildLRA();
    sim.addSphereCollider(glm::vec3(0.0f, -1.0f, 0.0f), 0.2f);

    // Collect push-group messages through a callback (the message log keeps
    // only a few). The test's own debug group scopes the message-control
    // changes: popping it restores them. The rest is put back by hand.
    struct DebugStateScope
    {
        GLDEBUGPROC callback = nullptr;
        void* user = nullptr;
        GLboolean output = GL_FALSE;
        GLboolean synchronous = GL_FALSE;

        DebugStateScope()
        {
            glGetPointerv(GL_DEBUG_CALLBACK_FUNCTION, reinterpret_cast<void**>(&callback));
            glGetPointerv(GL_DEBUG_CALLBACK_USER_PARAM, &user);
            output = glIsEnabled(GL_DEBUG_OUTPUT);
            synchronous = glIsEnabled(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, "GpuClothDebugGroups");
        }
        ~DebugStateScope()
        {
            glPopDebugGroup();
            glDebugMessageCallback(callback, user);
            if (synchronous)
            {
                glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            }
            else
            {
                glDisable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            }
            if (output)
            {
                glEnable(GL_DEBUG_OUTPUT);
            }
            else
            {
                glDisable(GL_DEBUG_OUTPUT);
            }
        }
    };

    std::vector<std::string> labels;
    {
        DebugStateScope scope;
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(
            [](GLenum, GLenum type, GLuint, GLenum, GLsizei length, const GLchar* message,
               const void* user)
            {
                if (type == GL_DEBUG_TYPE_PUSH_GROUP)
                {
                    auto* out = static_cast<std::vector<std::string>*>(const_cast<void*>(user));
                    out->emplace_back(message, static_cast<size_t>(length));
                }
            },
            &labels);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_FALSE);
        glDebugMessageControl(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_PUSH_GROUP,
                              GL_DONT_CARE, 0, nullptr, GL_TRUE);

        // The test context is not created as a debug context, and a driver
        // may deliver no messages to one.
        glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, "probe");
        glPopDebugGroup();
        if (labels.empty())
        {
            GTEST_SKIP() << "this context delivers no debug messages";
        }
        labels.clear();

        sim.simulate(1.0f / 60.0f);
        glFinish();
    }

    auto has = [&](const char* name)
    {
        return std::find(labels.begin(), labels.end(), std::string(name)) != labels.end();
    };
    for (const char* name : {"ClothCompute::wind", "ClothCompute::integrate",
                             "ClothCompute::constraints", "ClothCompute::dihedral",
                             "ClothCompute::collision", "ClothCompute::lra",
                             "ClothCompute::velocity", "ClothCompute::normals"})
    {
        EXPECT_TRUE(has(name)) << name << " has no debug group (" << labels.size()
                               << " groups seen)";
    }
}
