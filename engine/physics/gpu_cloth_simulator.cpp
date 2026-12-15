// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gpu_cloth_simulator.cpp
/// @brief GpuClothSimulator skeleton — Phase 9B Step 2.

#include "physics/gpu_cloth_simulator.h"
#include "core/logger.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Vestige
{

namespace
{
// Cl9 SOR over-relaxation factor for the distance-constraint correction. ω ∈ (1, 2)
// accelerates coloured Gauss-Seidel. 1.8 was picked empirically against the Cl1
// stiff-drape parity harness (12×12, 4-corner-pinned): with 16 iterations it
// brings the GPU drape to ~3% Hausdorff of the CPU reference — comfortably under
// the 5% gate, with margin to the ω = 2 divergence bound for stiffer configs.
// Leaves the converged solution (C == 0) unchanged — only the rate moves.
// TODO: revisit via Formula Workbench — fit ω(gridDim, compliance) from a
// convergence sweep rather than this single empirical constant.
constexpr float CLOTH_SOR_OMEGA = 1.8f;

/// Inverse mass of a FREE particle, matching `ClothSimulator`'s
/// `1.0f / config.particleMass` (3D_E-0630).
///
/// The GPU packs this into `positions[i].w`, which every constraint shader
/// consumes as the XPBD weight: `lambda = -C / (w0 + w1 + alphaTilde)` and
/// `dp = w * lambda * n`. A bare `1.0f` here made the GPU ignore
/// `particleMass` entirely -- at linenCurtain's shipped 0.02 kg the CPU
/// solves with w = 50 and the GPU with w = 1, so every compliant constraint
/// was far weaker on the GPU. A PINNED particle is 0.0 and is not this.
///
/// Guarded rather than asserted: `setParticleMass` refuses a non-positive
/// mass and `initialize` validates the config, so the fallback is
/// unreachable through the public API. It is here because a zero would
/// divide into every particle's weight at once.
inline float freeInverseMass(const ClothConfig& cfg)
{
    return (cfg.particleMass > 0.0f) ? (1.0f / cfg.particleMass) : 1.0f;
}

/// Names one compute pass in GPU captures (RenderDoc): a
/// "ClothCompute::<phase>" debug group for as long as it lives (spec.md,
/// profiler markers).
class ClothComputeGroup
{
public:
    explicit ClothComputeGroup(const char* label)
    {
        glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, label);
    }
    ~ClothComputeGroup() { glPopDebugGroup(); }

    ClothComputeGroup(const ClothComputeGroup&) = delete;
    ClothComputeGroup& operator=(const ClothComputeGroup&) = delete;
};
}  // namespace

GpuClothSimulator::GpuClothSimulator() = default;

GpuClothSimulator::~GpuClothSimulator()
{
    destroyBuffers();
}

bool GpuClothSimulator::isSupported()
{
    // Probe is safe to call without a context. GLAD reports zero / nulls
    // for the version query when no context is current; treat that as
    // "not supported" rather than crashing on the GL call.
    if (glfwGetCurrentContext() == nullptr) return false;

    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);

    // Compute shaders + SSBO are core in 4.3. We require 4.5 because the
    // engine uses glCreateBuffers / glNamedBufferStorage (DSA, 4.5 core).
    return (major > 4) || (major == 4 && minor >= 5);
}

void GpuClothSimulator::setShaderPath(const std::string& path)
{
    m_shaderPath = path;
}

void GpuClothSimulator::setSubsteps(int substeps)
{
    substeps = std::clamp(substeps, 1, MAX_SUBSTEPS);
    m_substeps = substeps;
    m_config.substeps = substeps;
}

void GpuClothSimulator::setParticleMass(float mass)
{
    if (!(mass > 0.0f) || !std::isfinite(mass)) return;  // as the CPU backend
    m_config.particleMass = mass;

    // On GPU, particle mass translates to positions[i].w (inverse mass).
    // `uploadPinsIfDirty` re-packs w from `m_invMassMirror`, so the mirror
    // has to move first -- marking the buffer dirty alone re-uploaded the
    // OLD weights and live mass tuning silently did nothing (3D_E-0630).
    //
    // FREE particles only. A pinned particle is 0.0 by definition and must
    // stay pinned across a mass change; `unpinParticle` restores it to the
    // new free weight through the same helper.
    const float w = freeInverseMass(m_config);
    for (float& slot : m_invMassMirror)
    {
        if (slot != 0.0f) slot = w;
    }

    m_pinsDirty = true;
}

void GpuClothSimulator::setAdaptiveDamping(float factor)
{
    m_adaptiveDampingFactor = std::max(0.0f, factor);  // Matches ClothSimulator.
}

void GpuClothSimulator::setStretchCompliance(float compliance)
{
    m_config.stretchCompliance = std::max(0.0f, compliance);  // As on the CPU.
    m_compliancesDirty = true;
}

void GpuClothSimulator::setShearCompliance(float compliance)
{
    m_config.shearCompliance = std::max(0.0f, compliance);  // As on the CPU.
    m_compliancesDirty = true;
}

void GpuClothSimulator::setBendCompliance(float compliance)
{
    m_config.bendCompliance = std::max(0.0f, compliance);  // As on the CPU.
    m_compliancesDirty = true;
}

void GpuClothSimulator::setDihedralBendCompliance(float compliance)
{
    // Phase 10.9 Cl4 — match the CPU's clamp-to-non-negative semantics so
    // a misconfigured preset can't flip the sign of the XPBD restoring force.
    const float c = std::max(0.0f, compliance);
    m_dihedralCompliance = c;

    // Walk the CPU mirror of the dihedral SSBO updating each constraint's
    // compliance field in place, then re-upload the whole vector. The CPU
    // mirror stays authoritative so a future `reset()` or rebuild path
    // picks up the latest value automatically.
    for (auto& d : m_dihedrals)
    {
        d.compliance = c;
    }

    if (m_dihedralsSSBO != 0 && m_dihedralCount > 0)
    {
        glNamedBufferSubData(
            m_dihedralsSSBO, 0,
            static_cast<GLsizeiptr>(m_dihedralCount * sizeof(GpuDihedralConstraint)),
            m_dihedrals.data());
    }
}

void GpuClothSimulator::setSolverIterations(int iterations)
{
    // mode == None: floor 1 (today's default). mode != None: floor S+1 so the
    // accelerator actually engages (Cl9 invariant S < solverIterations).
    const int floorIters = (m_convergenceMode == ClothConvergenceMode::None)
                               ? 1
                               : (CLOTH_CHEBYSHEV_DELAY + 1);
    m_solverIterations = std::clamp(iterations, floorIters, MAX_SOLVER_ITERS);
}

void GpuClothSimulator::setConvergenceMode(ClothConvergenceMode mode)
{
    m_convergenceMode = mode;
    if (mode != ClothConvergenceMode::None
        && m_solverIterations < CLOTH_CHEBYSHEV_DELAY + 1)
    {
        m_solverIterations = CLOTH_CHEBYSHEV_DELAY + 1;
    }
}

// setWind / setWindQuality / getWind* / setDragCoefficient / setWindVelocity
// are inline in the header (Sh4b) — they delegate to the shared ClothWindModel.

void GpuClothSimulator::addSphereCollider(const glm::vec3& center, float radius)
{
    // No sphere unless the radius is positive and finite (NaN included). The
    // CPU backend used to clamp such a radius to 1 mm and keep an unseen
    // collider, so the two backends disagreed (lane-07 lead).
    if (!(radius > 0.0f) || !std::isfinite(radius)) return;
    if (m_sphereColliders.size() >= static_cast<size_t>(MAX_GPU_SPHERE_COLLIDERS))
    {
        Logger::warning("[GpuClothSimulator] sphere collider cap reached ("
                        + std::to_string(MAX_GPU_SPHERE_COLLIDERS)
                        + "); silently dropping this one");
        return;
    }
    m_sphereColliders.emplace_back(center, radius);
    m_collidersDirty = true;
}

void GpuClothSimulator::clearSphereColliders()
{
    if (m_sphereColliders.empty()) return;
    m_sphereColliders.clear();
    m_collidersDirty = true;
}

bool GpuClothSimulator::addPlaneCollider(const glm::vec3& normal, float offset)
{
    const float len = glm::length(normal);
    if (len <= 1e-7f) return false;
    if (m_planeColliders.size() >= static_cast<size_t>(MAX_GPU_PLANE_COLLIDERS))
    {
        Logger::warning("[GpuClothSimulator] plane collider cap reached ("
                        + std::to_string(MAX_GPU_PLANE_COLLIDERS)
                        + "); silently dropping this one");
        return false;
    }
    m_planeColliders.emplace_back(normal / len, offset);
    m_collidersDirty = true;
    return true;
}

void GpuClothSimulator::clearPlaneColliders()
{
    if (m_planeColliders.empty()) return;
    m_planeColliders.clear();
    m_collidersDirty = true;
}

void GpuClothSimulator::setGroundPlane(float worldY)
{
    if (worldY == m_groundY) return;
    m_groundY = worldY;
    m_collidersDirty = true;
}

void GpuClothSimulator::setCollisionMargin(float margin)
{
    if (margin < 0.0f) margin = 0.0f;
    if (margin == m_collisionMargin) return;
    m_collisionMargin = margin;
    m_collidersDirty = true;
}

void GpuClothSimulator::setFriction(float staticCoeff, float kineticCoeff)
{
    // Match CPU `ClothSimulator::setFriction` semantics: clamp negatives to 0.
    const float s = std::max(0.0f, staticCoeff);
    const float k = std::max(0.0f, kineticCoeff);
    if (s == m_staticFriction && k == m_kineticFriction) return;
    m_staticFriction  = s;
    m_kineticFriction = k;
    m_collidersDirty  = true;  // Re-upload Colliders UBO on next simulate().
}

// Cylinder / box colliders — GPU backend doesn't implement these yet. Logged
// once per backend instance so a call site driving both CPU and GPU doesn't
// flood the log. See `docs/phases/phase_09b_gpu_cloth_design.md` § 9.
void GpuClothSimulator::addCylinderCollider(const glm::vec3& /*base*/,
                                             float /*radius*/, float /*height*/)
{
    static bool warned = false;
    if (!warned)
    {
        Logger::warning("[GpuClothSimulator] cylinder colliders are CPU-only; "
                        "GPU backend will ignore them");
        warned = true;
    }
}

void GpuClothSimulator::clearCylinderColliders() {}

void GpuClothSimulator::addBoxCollider(const glm::vec3& /*mn*/, const glm::vec3& /*mx*/)
{
    static bool warned = false;
    if (!warned)
    {
        Logger::warning("[GpuClothSimulator] box colliders are CPU-only; "
                        "GPU backend will ignore them");
        warned = true;
    }
}

void GpuClothSimulator::clearBoxColliders() {}

// Pin edits write the CPU mirror, and the next simulate() re-uploads the whole
// positions buffer from it (uploadPinsIfDirty). Each edit therefore refreshes
// the mirror from the GPU first; otherwise a mirror nobody has read since the
// last simulate() snaps the cloth back to its last-read shape (3D_E-0752).
bool GpuClothSimulator::pinParticle(uint32_t index, const glm::vec3& worldPos)
{
    if (index >= m_particleCount) return false;
    readbackPositionsIfDirty();
    m_positionMirror[index] = worldPos;
    m_pinTargets[index]     = worldPos;
    if (m_invMassMirror[index] != 0.0f)
    {
        m_invMassMirror[index] = 0.0f;
        m_pinIndices.push_back(index);
    }
    m_pinsDirty = true;
    wakeForPinEdit();
    return true;
}

void GpuClothSimulator::unpinParticle(uint32_t index)
{
    if (index >= m_particleCount) return;
    if (m_invMassMirror[index] == 0.0f)
    {
        readbackPositionsIfDirty();
        m_invMassMirror[index] = freeInverseMass(m_config);
        m_pinIndices.erase(
            std::remove(m_pinIndices.begin(), m_pinIndices.end(), index),
            m_pinIndices.end());
        m_pinsDirty = true;
        wakeForPinEdit();
    }
}

void GpuClothSimulator::setPinPosition(uint32_t index, const glm::vec3& worldPos)
{
    if (index >= m_particleCount) return;
    if (m_invMassMirror[index] != 0.0f) return;  // Not pinned: silently ignore.
    readbackPositionsIfDirty();
    m_positionMirror[index] = worldPos;
    m_pinTargets[index]     = worldPos;
    m_pinsDirty = true;
    wakeForPinEdit();
}

// As on the CPU: a pin edit wakes a sleeping cloth (3D_E-0753).
void GpuClothSimulator::wakeForPinEdit()
{
    m_sleeping    = false;
    m_sleepFrames = 0;
    discardQueuedSleepStatistics();  // Summed before the edit.
}

bool GpuClothSimulator::isParticlePinned(uint32_t index) const
{
    return index < m_invMassMirror.size() && m_invMassMirror[index] == 0.0f;
}

void GpuClothSimulator::rebuildLRA()
{
    m_lras.clear();
    if (m_pinIndices.empty())
    {
        m_lraCount = 0;
        m_lraSSBO.reset();
        return;
    }

    readbackPositionsIfDirty();  // The mirror is stale after a simulate().
    generateLraConstraints(m_positionMirror, m_pinIndices, m_lras);
    m_lraCount = static_cast<uint32_t>(m_lras.size());
    if (m_lraCount == 0) return;

    // Re-allocate the SSBO if size changed (or first build).
    m_lraSSBO.reset();
    m_lraSSBO.create();
    glNamedBufferStorage(
        m_lraSSBO,
        static_cast<GLsizeiptr>(m_lraCount * sizeof(GpuLraConstraint)),
        m_lras.data(),
        /*flags=*/0);
}

void GpuClothSimulator::uploadPinsIfDirty()
{
    if (!m_pinsDirty || m_positionsSSBO == 0) return;

    // Re-pack the entire positions buffer from the CPU mirror. Cheap (a few
    // hundred KB at typical sizes) and avoids tracking per-particle dirty
    // bits. Velocities for newly-pinned particles are zeroed so the integrate
    // shader's w==0 short-circuit can't be sabotaged by stale velocity.
    std::vector<glm::vec4> packed(m_particleCount);
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        packed[i] = glm::vec4(m_positionMirror[i], m_invMassMirror[i]);
    }
    const GLsizeiptr bytes =
        static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4));
    glNamedBufferSubData(m_positionsSSBO,     0, bytes, packed.data());
    glNamedBufferSubData(m_prevPositionsSSBO, 0, bytes, packed.data());

    // Phase 10.9 Cl3: zero velocities for currently-pinned particles via
    // tiny per-slot writes rather than the previous full-buffer readback +
    // CPU-merge + re-upload. The integrate shader short-circuits on
    // `invMass==0`, so non-pinned slots can keep whatever velocity they
    // had — there's no need to fetch and rewrite them. The wind shader
    // (which doesn't gate on invMass) would otherwise let gravity drift
    // accumulate on pinned slots; zeroing here keeps that bounded so a
    // later unpin doesn't snap the particle off with months of cruft.
    constexpr glm::vec4 kZero(0.0f);
    for (uint32_t p : m_pinIndices)
    {
        const GLintptr off =
            static_cast<GLintptr>(static_cast<size_t>(p) * sizeof(glm::vec4));
        glNamedBufferSubData(m_velocitiesSSBO, off,
                             static_cast<GLsizeiptr>(sizeof(glm::vec4)),
                             &kZero);
    }

    m_pinsDirty = false;
}

void GpuClothSimulator::initialize(const ClothConfig& asked, uint32_t seed)
{
    // The same cap as the CPU backend, taken before anything reads the grid
    // size; getConfig() then reports the grid that was built.
    ClothConfig config = asked;
    config.width = std::min(config.width, kMaxClothGridSide);
    config.height = std::min(config.height, kMaxClothGridSide);

    if (m_initialized) destroyBuffers();
    // Every reject below returns early, so clear this FIRST. Otherwise a
    // failed re-initialise leaves the previous run's `true` in place and the
    // caller is told a cloth exists that does not (3D_E-0630).
    m_initialized = false;

    // ---- Config validation, matching `ClothSimulator::initialize` ---------
    //
    // The GPU backend checked only for a zero particle count, so a config the
    // CPU refuses produced an uninitialised CPU cloth and a LIVE GPU one --
    // and the engine chooses the backend by cloth size, so which you got
    // depended on the grid rather than on the config.

    // A cloth needs at least one quad in each direction; the constraint and
    // dihedral builders assume it.
    if (config.width < 2 || config.height < 2)
    {
        Logger::warning("[GpuClothSimulator] Refusing a grid smaller than 2x2");
        return;
    }

    // Cannot overflow 32 bits: each side is at most kMaxClothGridSide.
    const uint32_t particleCount = config.width * config.height;

    // Non-positive mass would invert gravity; NaN passes every `<=` test
    // (a comparison with NaN is false) and would poison each particle's
    // inverse mass, then its velocity, position and the mesh upload.
    if (!(config.particleMass > 0.0f) || !std::isfinite(config.particleMass))
    {
        Logger::warning("[GpuClothSimulator] Refusing a non-positive or "
                        "non-finite particleMass");
        return;
    }

    if (!(config.spacing > 0.0f) || !std::isfinite(config.spacing) ||
        !std::isfinite(config.damping)  ||
        !std::isfinite(config.gravity.x) ||
        !std::isfinite(config.gravity.y) ||
        !std::isfinite(config.gravity.z))
    {
        Logger::warning("[GpuClothSimulator] Refusing a non-finite spacing, "
                        "damping or gravity");
        return;
    }

    if (!sanitizeClothCompliances(config))
    {
        Logger::warning("[GpuClothSimulator] Refusing a non-finite compliance");
        return;
    }
    // ---- end validation --------------------------------------------------

    m_config        = config;  // Cached for live-tuning mutators + getConfig().
    m_gridW = config.width;
    m_gridH = config.height;
    m_particleCount = particleCount;
    m_gravity       = config.gravity;
    m_damping       = config.damping;
    m_substeps      = std::clamp(config.substeps, 1, MAX_SUBSTEPS);  // SECURITY's cap
    m_config.substeps = m_substeps;

    // Seed the shared wind model's gust state machine (same RNG order as the
    // CPU backend, so a given seed yields identical gust timing on both).
    m_windModel.seedAndInit(seed);
    m_sleeping    = false;
    m_sleepFrames = 0;

    if (m_particleCount == 0)
    {
        Logger::warning("[GpuClothSimulator] Refusing to initialize with zero particles");
        return;
    }

    buildInitialGrid(config);
    createBuffers();
    buildAndUploadConstraints(config);
    buildAndUploadDihedrals(config);
    buildAndUploadTriangles();
    loadShadersIfNeeded();

    m_initialized = true;
    Logger::info("[GpuClothSimulator] Initialized "
                 + std::to_string(m_gridW) + "x" + std::to_string(m_gridH)
                 + " grid (" + std::to_string(m_particleCount) + " particles), "
                 + (m_shadersLoaded ? "compute pipeline live"
                                    : "compute pipeline OFF (no shader path)"));
}

void GpuClothSimulator::loadShadersIfNeeded()
{
    if (m_shadersLoaded || m_shaderPath.empty()) return;

    const std::string windPath        = m_shaderPath + "/cloth_wind.comp.glsl";
    const std::string integPath       = m_shaderPath + "/cloth_integrate.comp.glsl";
    const std::string constraintsPath = m_shaderPath + "/cloth_constraints.comp.glsl";

    if (!m_windShader.loadComputeShader(windPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + windPath);
        return;
    }
    if (!m_integrateShader.loadComputeShader(integPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + integPath);
        return;
    }
    if (!m_constraintsShader.loadComputeShader(constraintsPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + constraintsPath);
        return;
    }
    const std::string dihedralPath = m_shaderPath + "/cloth_dihedral.comp.glsl";
    if (!m_dihedralShader.loadComputeShader(dihedralPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + dihedralPath);
        return;
    }
    const std::string collisionPath = m_shaderPath + "/cloth_collision.comp.glsl";
    if (!m_collisionShader.loadComputeShader(collisionPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + collisionPath);
        return;
    }
    const std::string normalsPath = m_shaderPath + "/cloth_normals.comp.glsl";
    if (!m_normalsShader.loadComputeShader(normalsPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + normalsPath);
        return;
    }
    const std::string lraPath = m_shaderPath + "/cloth_lra.comp.glsl";
    if (!m_lraShader.loadComputeShader(lraPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + lraPath);
        return;
    }
    // Phase 10.9 Sh4a — per-triangle aerodynamic drag (APPROXIMATE + FULL tiers).
    const std::string windDragPath = m_shaderPath + "/cloth_wind_drag.comp.glsl";
    if (!m_windDragShader.loadComputeShader(windDragPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + windDragPath);
        return;
    }
    // Phase 10.9 Sh4b — per-particle FBM perturbation (FULL tier only).
    const std::string windFbmPath = m_shaderPath + "/cloth_wind_fbm.comp.glsl";
    if (!m_windFbmShader.loadComputeShader(windFbmPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + windFbmPath);
        return;
    }
    // Phase 10.9 Cl10 — substep-end velocity recovery + damping.
    const std::string velocityPath = m_shaderPath + "/cloth_velocity.comp.glsl";
    if (!m_velocityShader.loadComputeShader(velocityPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + velocityPath);
        return;
    }
    // FULL wind — per-triangle turbulence from the GPU positions (3D_E-1229).
    const std::string windTurbulencePath = m_shaderPath + "/cloth_wind_turbulence.comp.glsl";
    if (!m_windTurbulenceShader.loadComputeShader(windTurbulencePath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + windTurbulencePath);
        return;
    }
    // Phase 10.9 Cl10 — speed / kinetic-energy sums (adaptive damping, sleep).
    const std::string velocityStatsPath = m_shaderPath + "/cloth_velocity_stats.comp.glsl";
    if (!m_velocityStatsShader.loadComputeShader(velocityStatsPath))
    {
        Logger::error("[GpuClothSimulator] Failed to load " + velocityStatsPath);
        return;
    }
    m_shadersLoaded = true;
}

void GpuClothSimulator::uploadCollidersIfDirty()
{
    if (!m_collidersDirty) return;

    // std140 layout — array stride for vec4 is 16, so the C++ side just needs
    // contiguous glm::vec4 arrays. Pad unused slots to zero so the shader's
    // bounded loop is harmless when sphereCount/planeCount < MAX_*.
    // std140 packs the trailing scalar block into a single 16-byte slot;
    // groundY + collisionMargin + staticFriction + kineticFriction = 4 floats
    // = exactly one slot. Adding the friction pair in-line keeps the block
    // alignment unchanged from the pre-Sh3 layout.
    struct ColliderBlock
    {
        glm::vec4 spheres[MAX_GPU_SPHERE_COLLIDERS];
        glm::vec4 planes [MAX_GPU_PLANE_COLLIDERS];
        int   sphereCount;
        int   planeCount;
        float groundY;
        float collisionMargin;
        float staticFriction;   ///< Phase 10.9 Sh3 — Coulomb static coeff.
        float kineticFriction;  ///< Phase 10.9 Sh3 — Coulomb kinetic coeff.
        float _pad0;            ///< std140 pad — keep block 16-byte aligned.
        float _pad1;
    };
    static_assert(sizeof(ColliderBlock) % 16 == 0,
                  "ColliderBlock must be 16-byte aligned for std140 UBO upload");

    if (m_collidersUBO == 0)
    {
        m_collidersUBO.create();
        glNamedBufferStorage(m_collidersUBO, sizeof(ColliderBlock),
                              nullptr, GL_DYNAMIC_STORAGE_BIT);
    }

    ColliderBlock block{};
    const size_t sphereN = std::min(m_sphereColliders.size(),
                                     static_cast<size_t>(MAX_GPU_SPHERE_COLLIDERS));
    const size_t planeN  = std::min(m_planeColliders.size(),
                                     static_cast<size_t>(MAX_GPU_PLANE_COLLIDERS));
    for (size_t i = 0; i < sphereN; ++i) block.spheres[i] = m_sphereColliders[i];
    for (size_t i = 0; i < planeN;  ++i) block.planes[i]  = m_planeColliders[i];
    block.sphereCount     = static_cast<int>(sphereN);
    block.planeCount      = static_cast<int>(planeN);
    block.groundY         = m_groundY;
    block.collisionMargin = m_collisionMargin;
    block.staticFriction  = m_staticFriction;
    block.kineticFriction = m_kineticFriction;

    glNamedBufferSubData(m_collidersUBO, 0, sizeof(ColliderBlock), &block);
    m_collidersDirty = false;
}

void GpuClothSimulator::buildAndUploadConstraints(const ClothConfig& config)
{
    m_constraints.clear();
    m_colourRanges.clear();
    m_constraintCount = 0;

    generateGridConstraints(m_gridW, m_gridH, m_positionMirror,
                             config.stretchCompliance,
                             config.shearCompliance,
                             config.bendCompliance,
                             m_constraints);
    if (m_constraints.empty()) return;

    m_colourRanges = colourConstraints(m_constraints, m_particleCount);
    m_constraintCount = static_cast<uint32_t>(m_constraints.size());

    m_constraintsSSBO.create();
    glNamedBufferStorage(
        m_constraintsSSBO,
        static_cast<GLsizeiptr>(m_constraintCount * sizeof(GpuConstraint)),
        m_constraints.data(),
        GL_DYNAMIC_STORAGE_BIT);  // Live compliance edits rewrite it (3D_E-0778).

    Logger::info("[GpuClothSimulator] Built " + std::to_string(m_constraintCount)
                 + " constraints in " + std::to_string(m_colourRanges.size())
                 + " colour groups");
}

// The constraints were coloured, so they are no longer in generation order and
// carry no type. A constraint's type follows from the grid step between its
// two particles: one cell is stretch, one diagonal is shear, two cells is bend
// (generateGridConstraints). 3D_E-0778.
void GpuClothSimulator::uploadCompliancesIfDirty()
{
    if (!m_compliancesDirty || m_constraintsSSBO == 0) return;

    for (GpuConstraint& c : m_constraints)
    {
        const int dx = std::abs(static_cast<int>(c.i1 % m_gridW) - static_cast<int>(c.i0 % m_gridW));
        const int dz = std::abs(static_cast<int>(c.i1 / m_gridW) - static_cast<int>(c.i0 / m_gridW));
        if (dx + dz == 1)
            c.compliance = m_config.stretchCompliance;
        else if (dx == 1 && dz == 1)
            c.compliance = m_config.shearCompliance;
        else
            c.compliance = m_config.bendCompliance;
    }
    glNamedBufferSubData(
        m_constraintsSSBO, 0,
        static_cast<GLsizeiptr>(m_constraintCount * sizeof(GpuConstraint)),
        m_constraints.data());
    m_compliancesDirty = false;
}

void GpuClothSimulator::buildAndUploadDihedrals(const ClothConfig& config)
{
    m_dihedrals.clear();
    m_dihedralColourRanges.clear();
    m_dihedralCount = 0;

    // Phase 10.9 Cl4 — runtime dihedral compliance is now exposed via
    // `setDihedralBendCompliance` (mirrors the CPU surface). Initial build
    // uses the current m_dihedralCompliance value, which defaults to
    // kDefaultDihedralBendCompliance as on the CPU. Subsequent setter calls
    // re-upload the SSBO in place rather than re-running this builder.
    (void)config;  // bend distance compliance is separate (config.bendCompliance is for Step 5).

    generateDihedralConstraints(m_indices, m_positionMirror,
                                 m_dihedralCompliance, m_dihedrals);
    if (m_dihedrals.empty()) return;

    m_dihedralColourRanges = colourDihedralConstraints(m_dihedrals, m_particleCount);
    m_dihedralCount = static_cast<uint32_t>(m_dihedrals.size());

    m_dihedralsSSBO.create();
    glNamedBufferStorage(
        m_dihedralsSSBO,
        static_cast<GLsizeiptr>(m_dihedralCount * sizeof(GpuDihedralConstraint)),
        m_dihedrals.data(),
        GL_DYNAMIC_STORAGE_BIT);  // setDihedralBendCompliance rewrites it.

    Logger::info("[GpuClothSimulator] Built " + std::to_string(m_dihedralCount)
                 + " dihedrals in " + std::to_string(m_dihedralColourRanges.size())
                 + " colour groups");
}

void GpuClothSimulator::buildAndUploadTriangles()
{
    m_triangles.clear();
    m_triangleColourRanges.clear();
    m_triangleCount = 0;
    m_trianglesSSBO.reset();
    m_triangleTurbSSBO.reset();
    if (m_indices.empty()) return;

    m_triangleColourRanges = colourTriangleConstraints(m_indices, m_particleCount, m_triangles);
    if (m_triangles.empty()) return;

    m_triangleCount = static_cast<uint32_t>(m_triangles.size());
    m_trianglesSSBO.create();
    glNamedBufferStorage(
        m_trianglesSSBO,
        static_cast<GLsizeiptr>(m_triangleCount * sizeof(GpuTriangle)),
        m_triangles.data(),
        /*flags=*/0);

    // Phase 10.9 Sh4b — per-triangle turbulence factor (FULL tier), one float
    // per triangle in ORIGINAL order (the drag shader indexes it via the
    // GpuTriangle.origIndex lane). cloth_wind_turbulence writes it each FULL
    // frame (3D_E-1229); start at 1.0 (turbulence-neutral) so a FULL drag
    // dispatch before the first write leaves the wind unscaled.
    const std::vector<float> oneTurb(m_triangleCount, 1.0f);
    m_triangleTurbSSBO.create();
    glNamedBufferStorage(
        m_triangleTurbSSBO,
        static_cast<GLsizeiptr>(m_triangleCount * sizeof(float)),
        oneTurb.data(),
        /*flags=*/0);  // Only shaders write it.

    Logger::info("[GpuClothSimulator] Built " + std::to_string(m_triangleCount)
                 + " triangles in " + std::to_string(m_triangleColourRanges.size())
                 + " colour groups (Sh4a/Sh4b wind-drag)");
}

void GpuClothSimulator::simulate(float deltaTime)
{
    if (!m_initialized || !m_shadersLoaded) return;
    if (deltaTime <= 0.0f) return;

    uploadCollidersIfDirty();
    uploadPinsIfDirty();
    uploadCompliancesIfDirty();

    // Phase 10.9 Cl10 — sleep. Advance the gust clock BEFORE the sleep check,
    // as the CPU does, so a sleeping cloth still sees the gust that wakes it.
    // The wake gate (0.1) sits above the enter gate (0.05) on purpose: the gap
    // stops a cloth on the boundary sleeping and waking every frame.
    m_windModel.advance(deltaTime);
    if (m_sleeping)
    {
        if (m_windModel.gustCurrent() > 0.1f)
        {
            m_sleeping    = false;  // Wind returned: wake.
            m_sleepFrames = 0;
        }
        else
        {
            return;  // Asleep: no dispatches at all this frame.
        }
    }

    const GLuint particleGroups = (m_particleCount + 63u) / 64u;
    const float  dtSub          = deltaTime / static_cast<float>(m_substeps);
    const float  dtSubSquared   = dtSub * dtSub;

    // Phase 10.9 Cl1 — `ClothConfig::damping` is documented and applied by the
    // CPU `ClothSimulator` as a PER-SUBSTEP velocity coefficient
    // (`cloth_simulator.h:33`, `cloth_simulator.cpp:393-405`:
    // `v *= 1 - min(damping, 0.95)` once per substep). The earlier
    // divide-by-substeps here treated it as a per-frame coefficient, which
    // made the GPU damp ~`substeps`× less than the CPU and the two backends
    // diverge by metres in a 2 s free-fall (Cl1 parity harness). Match the
    // CPU's per-substep convention and clamp exactly as the CPU does.
    const float dampingPerSub = std::min(0.95f, std::max(0.0f, m_damping));

    // --- Per-frame wind precompute (Phase 10.9 Sh4b) ------------------------
    // Recompute the FBM cache once per frame (constant across substeps; the
    // gust clock advanced above), exactly like the CPU backend. The FULL tier's
    // per-triangle turbulence needs the frame-start positions, which live here
    // on the GPU: cloth_wind_turbulence computes it below, so the model gets no
    // triangles and the positions are not read back each frame (3D_E-1229).
    const bool windFull = (m_windModel.windQuality() == ClothWindQuality::FULL);
    static const std::vector<uint32_t> kNoTriangles;
    m_windModel.precompute(m_gridW, m_gridH, m_positionMirror, m_invMassMirror, kNoTriangles);

    const bool windActive = m_windModel.precomputed();  // false for SIMPLE / zero strength
    const glm::vec3 baseWindVel = m_windModel.baseWindVelocity();

    // Upload the FULL-tier caches to their SSBOs (consumed every substep below).
    if (windFull && windActive)
    {
        const std::vector<glm::vec3>& fbm = m_windModel.particleWind();
        if (!fbm.empty() && m_particleWindFbmSSBO != 0)
        {
            m_fbmUploadScratch.resize(fbm.size());
            for (size_t i = 0; i < fbm.size(); ++i)
            {
                m_fbmUploadScratch[i] = glm::vec4(fbm[i], 0.0f);
            }
            glNamedBufferSubData(m_particleWindFbmSSBO, 0,
                static_cast<GLsizeiptr>(m_fbmUploadScratch.size() * sizeof(glm::vec4)),
                m_fbmUploadScratch.data());
        }
        if (m_triangleCount > 0 && m_triangleTurbSSBO != 0)
        {
            const ClothComputeGroup group("ClothCompute::windTurbulence");
            m_windTurbulenceShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,      m_positionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_INDICES,        m_indicesSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_TRIANGLE_TURB,  m_triangleTurbSSBO);
            m_windTurbulenceShader.setUInt("u_triCount", m_triangleCount);
            m_windTurbulenceShader.setFloat("u_time",    m_windModel.elapsed());
            glDispatchCompute((m_triangleCount + 63u) / 64u, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }
    }

    // Phase 10.9 Cl10 — adaptive damping. The CPU scales damping by the RMS
    // speed of the free particles at the start of the frame. Sum it on the GPU;
    // the velocity pass reads the sums directly, so nothing is read back.
    if (m_adaptiveDampingFactor > 0.0f)
    {
        dispatchVelocityStats();
    }

    // Phase 10.9 Cl10 — rest-pose blend, the CPU's step 6: cloth with LRA
    // tethers moves toward its rest pose each substep, scaled by how calm the
    // wind is. Applied inside the velocity pass below.
    const float calm = 1.0f - m_windModel.gustCurrent();
    const float restBlendPerSub =
        (calm > 0.01f && m_lraCount > 0) ? kClothRestBlendPerSubstep * calm : 0.0f;

    for (int s = 0; s < m_substeps; ++s)
    {
        // 1. Gravity init pass → updates velocities only.
        {
            const ClothComputeGroup group("ClothCompute::wind");
            m_windShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES, m_velocitiesSSBO);
            m_windShader.setUInt("u_particleCount", m_particleCount);
            m_windShader.setVec3("u_gravity",       m_gravity);
            m_windShader.setFloat("u_deltaTime",    dtSub);
            glDispatchCompute(particleGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // 1a. Per-particle FBM perturbation (Phase 10.9 Sh4b, FULL tier only).
        //     Runs BEFORE the drag pass so the drag's vAvg reads the perturbed
        //     velocities — matching the CPU applyWind ordering. The cache is
        //     already invMass-scaled and zero for pinned particles.
        if (windFull && windActive)
        {
            const ClothComputeGroup group("ClothCompute::windFbm");
            m_windFbmShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES,        m_velocitiesSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_PARTICLE_WIND_FBM, m_particleWindFbmSSBO);
            m_windFbmShader.setUInt("u_particleCount", m_particleCount);
            m_windFbmShader.setFloat("u_deltaTime",    dtSub);
            glDispatchCompute(particleGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // 1b. Per-triangle aerodynamic drag (Phase 10.9 Sh4a/Sh4b) → updates
        //     velocities. One dispatch per colour group; within a colour no
        //     two triangles share a vertex (colourTriangleConstraints), so the
        //     direct per-vertex velocity writes are race-free without atomics.
        //     Mirrors the CPU substep's applyWind, which runs after gravity and
        //     before position prediction. Tier gating: SIMPLE / zero-strength →
        //     no drag (windActive false); FULL → per-triangle turbulence on.
        if (m_triangleCount > 0 && windActive)
        {
            const ClothComputeGroup group("ClothCompute::windDrag");
            m_windDragShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,      m_positionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES,     m_velocitiesSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_TRIANGLES,      m_trianglesSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_TRIANGLE_TURB,  m_triangleTurbSSBO);
            m_windDragShader.setVec3 ("u_windVelocity",  baseWindVel);
            m_windDragShader.setFloat("u_dragCoeff",     m_windModel.dragCoefficient());
            m_windDragShader.setFloat("u_deltaTime",     dtSub);
            m_windDragShader.setUInt ("u_useTurbulence", windFull ? 1u : 0u);
            for (const auto& range : m_triangleColourRanges)
            {
                if (range.count == 0) continue;
                m_windDragShader.setUInt("u_firstTri", range.offset);
                m_windDragShader.setUInt("u_triCount", range.count);
                const GLuint triGroups = (range.count + 63u) / 64u;
                glDispatchCompute(triGroups, 1, 1);
                glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
            }
        }

        // 2. Position prediction → updates positions + prev positions.
        {
            const ClothComputeGroup group("ClothCompute::integrate");
            m_integrateShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,      m_positionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_PREV_POSITIONS, m_prevPositionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES,     m_velocitiesSSBO);
            m_integrateShader.setUInt("u_particleCount", m_particleCount);
            m_integrateShader.setFloat("u_deltaTime",    dtSub);
            m_integrateShader.setFloat("u_maxTravel",    kClothMaxTravelPerSubstep);
            glDispatchCompute(particleGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // Cl9 convergence accelerator. The coloured-parallel Gauss-Seidel sweep
        // propagates a pin clamp only a bounded hop per sweep, so a stiff pinned
        // drape under-converges versus the CPU's sequential sweep. Run the
        // distance + dihedral solve `m_solverIterations` times per substep
        // (default 1 = pre-Cl9 behaviour), and over-relax the distance
        // correction by `solverOmega` for SOR/Chebyshev modes. Lambda is reset
        // every iteration and compliance is non-zero, so more iterations and
        // over-relaxation both STIFFEN the settled cloth — it does not keep the
        // CPU's equilibrium (Cl10 measured SOR x 16 ~8 % stiffer than the CPU,
        // while the default 1 iteration matches to ~0.1 %). Opt-in only.
        //
        // NOTE (Cl9 follow-up): `Chebyshev` currently routes through the SOR
        // over-relaxation path. The true Chebyshev semi-iterative combine (the
        // per-iterate blend, Wang 2015) is a separate pass whose exact form +
        // history-buffer count must be pinned against Wang Algorithm 1 — see the
        // implementation-pin warning in
        // docs/phases/phase_10_9_cloth_gpu_parity_design.md.
        const float solverOmega =
            (m_convergenceMode == ClothConvergenceMode::None) ? 1.0f : CLOTH_SOR_OMEGA;

        for (int solverIt = 0; solverIt < m_solverIterations; ++solverIt)
        {
            // 3. Distance-constraint solve — one Gauss-Seidel sweep through every
            //    colour. Within a colour, no two constraints share a particle, so
            //    the writes are race-free without atomics.
            if (m_constraintCount > 0)
            {
                const ClothComputeGroup group("ClothCompute::constraints");
                m_constraintsShader.use();
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,   m_positionsSSBO);
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_CONSTRAINTS, m_constraintsSSBO);
                m_constraintsShader.setFloat("u_dtSubSquared", dtSubSquared);
                m_constraintsShader.setFloat("u_omega",        solverOmega);
                for (const auto& range : m_colourRanges)
                {
                    if (range.count == 0) continue;
                    m_constraintsShader.setUInt("u_colorOffset", range.offset);
                    m_constraintsShader.setUInt("u_colorCount",  range.count);
                    const GLuint constraintGroups = (range.count + 63u) / 64u;
                    glDispatchCompute(constraintGroups, 1, 1);
                    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
                }
            }

            // 4. Dihedral bending solve — same per-colour structure, smaller
            //    workgroups (32 vs 64) because the per-thread register footprint is
            //    larger (4 particles + gradient computations).
            if (m_dihedralCount > 0)
            {
                const ClothComputeGroup group("ClothCompute::dihedral");
                m_dihedralShader.use();
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS, m_positionsSSBO);
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_DIHEDRALS, m_dihedralsSSBO);
                m_dihedralShader.setFloat("u_dtSubSquared", dtSubSquared);
                for (const auto& range : m_dihedralColourRanges)
                {
                    if (range.count == 0) continue;
                    m_dihedralShader.setUInt("u_colorOffset", range.offset);
                    m_dihedralShader.setUInt("u_colorCount",  range.count);
                    const GLuint dihedralGroups = (range.count + 31u) / 32u;
                    glDispatchCompute(dihedralGroups, 1, 1);
                    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
                }
            }
        }

        // 5. Collision response — sphere + plane + ground. One thread per
        //    particle; each particle is the unique writer of its position
        //    and velocity entries so no atomics are needed even though
        //    multiple colliders may all act on the same particle within
        //    one shader invocation (the loops are serial inside the thread).
        //    Two passes, as the CPU runs (its pin re-solve between them is a
        //    no-op here: pinned particles have w == 0 and are never moved).
        for (int collisionPass = 0; collisionPass < 2 && m_collidersUBO != 0; ++collisionPass)
        {
            const ClothComputeGroup group("ClothCompute::collision");
            m_collisionShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,  m_positionsSSBO);
            // Friction measures each particle's move from its substep start.
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_PREV_POSITIONS, m_prevPositionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES, m_velocitiesSSBO);
            glBindBufferBase(GL_UNIFORM_BUFFER,        BIND_COLLIDERS_UBO, m_collidersUBO);
            m_collisionShader.setUInt("u_particleCount", m_particleCount);
            glDispatchCompute(particleGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // 6. LRA tether solve — unilateral; each thread is the unique writer
        //    of its own particle, pin position is read-only. No colouring
        //    needed.
        if (m_lraCount > 0 && m_lraSSBO != 0)
        {
            const ClothComputeGroup group("ClothCompute::lra");
            m_lraShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS, m_positionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_LRAS,      m_lraSSBO);
            m_lraShader.setUInt("u_lraCount", m_lraCount);
            const GLuint lraGroups = (m_lraCount + 63u) / 64u;
            glDispatchCompute(lraGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }

        // 7. Rest-pose blend + velocity recovery (Phase 10.9 Cl10) — the CPU's
        //    steps 6 and 7: blend toward the rest pose, then v = (pos - prevPos)
        //    / dtSub and damping (plus adaptive damping). Runs last so the
        //    constraint, collision and LRA corrections all reach the velocity:
        //    a particle the solve holds still is left at rest. This overwrites
        //    the velocity the collision pass wrote, as the CPU does.
        {
            const ClothComputeGroup group("ClothCompute::velocity");
            m_velocityShader.use();
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,      m_positionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_PREV_POSITIONS, m_prevPositionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES,     m_velocitiesSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_REST_POSITIONS, m_restPositionsSSBO);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITY_STATS, m_velocityStatsSSBO);
            m_velocityShader.setUInt("u_particleCount",    m_particleCount);
            m_velocityShader.setFloat("u_deltaTime",       dtSub);
            m_velocityShader.setFloat("u_damping",         dampingPerSub);
            m_velocityShader.setFloat("u_restBlend",       restBlendPerSub);
            m_velocityShader.setFloat("u_adaptiveFactor",  m_adaptiveDampingFactor);
            glDispatchCompute(particleGroups, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        }
    }

    // 6. Normal recomputation — runs once per frame (not per substep) since
    //    normals are for rendering, not physics. One thread per particle walks
    //    the (up to) 6 grid-adjacent triangles via the cloth_normals shader.
    {
        const ClothComputeGroup group("ClothCompute::normals");
        dispatchNormalsShader(particleGroups);
    }

    // CPU mirror is now stale — refreshed lazily on getPositions() / getNormals().
    m_positionsDirty = true;
    m_normalsDirty   = true;

    // Phase 10.9 Cl10 — sleep detection, as at the end of the CPU's
    // simulate(): the GPU sums kinetic energy, the CPU decides. A threshold of
    // 0 can never be undercut (KE >= 0), so skip the sums there; the state is
    // the same either way.
    if (m_config.sleepThreshold > 0.0f)
    {
        queueSleepStatistics();
    }
}

void GpuClothSimulator::queueSleepStatistics()
{
    judgeFinishedSleepStatistics(/*waitForOldest=*/false);
    if (!m_sleeping && m_sleepStatsQueue.writeSlot() < 0)
    {
        // The GPU is a whole ring behind: wait for the oldest copy only.
        judgeFinishedSleepStatistics(/*waitForOldest=*/true);
    }
    if (m_sleeping) return;  // Asleep from this frame: its sums are moot.

    const int slot = m_sleepStatsQueue.writeSlot();
    if (slot < 0) return;  // The wait failed to free a slot; skip this frame.
    dispatchVelocityStats();
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);  // The copy reads the sums.
    glCopyNamedBufferSubData(m_velocityStatsSSBO, m_sleepStatsCopy[slot], 0, 0,
                             sizeof(glm::vec4));
    m_sleepStatsFence[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    m_sleepStatsGust[slot]  = m_windModel.gustCurrent();
    m_sleepStatsQueue.markWritten();
    // Submit now: a driver may signal a fence only when the whole batch it sits
    // in completes, and the next frame's work must not join this batch.
    glFlush();
}

void GpuClothSimulator::judgeFinishedSleepStatistics(bool waitForOldest)
{
    // Oldest first, so the consecutive-frame count sees the frames in order.
    m_sleepStatsQueue.takeFinished([this, &waitForOldest](int slot)
    {
        GLsync& fence = m_sleepStatsFence[slot];
        if (!m_sleeping)
        {
            const GLuint64 timeout = waitForOldest ? GL_TIMEOUT_IGNORED : 0;
            waitForOldest = false;
            const GLenum state = glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, timeout);
            if (state == GL_TIMEOUT_EXPIRED) return false;  // Still running: later.
            if (state == GL_WAIT_FAILED)
            {
                m_sleepFrames = 0;  // A frame went unjudged: the run is broken.
            }
            else
            {
                const GLuint copy = m_sleepStatsCopy[slot];
                const auto* stats = static_cast<const glm::vec4*>(
                    glMapNamedBufferRange(copy, 0, sizeof(glm::vec4), GL_MAP_READ_BIT));
                if (stats == nullptr)
                {
                    m_sleepFrames = 0;  // As for a failed wait.
                }
                else
                {
                    const glm::vec4 sums = *stats;
                    glUnmapNamedBuffer(copy);
                    judgeSleep(sums, m_sleepStatsGust[slot]);
                }
            }
        }
        // Once asleep, the copies still queued are dropped unread.
        glDeleteSync(fence);
        fence = nullptr;
        return true;
    });
}

void GpuClothSimulator::judgeSleep(const glm::vec4& stats, float gust)
{
    if (!(stats.z > 0.0f)) return;  // An all-pinned cloth never sleeps, as on the CPU.

    const float avgKE = stats.y / stats.z;
    if (!(avgKE < m_config.sleepThreshold && gust < 0.05f))
    {
        m_sleepFrames = 0;
        return;
    }
    // The sums are a frame or more old; like the CPU, sleep only while the
    // wind is calm now, too.
    if (++m_sleepFrames >= CLOTH_SLEEP_FRAME_COUNT && m_windModel.gustCurrent() < 0.05f)
    {
        // Zero every velocity for a clean rest state; the next frame's
        // early-out is what skips the dispatches. A cloth that wakes starts
        // counting afresh.
        m_sleeping = true;
        glClearNamedBufferData(m_velocitiesSSBO, GL_RGBA32F, GL_RGBA, GL_FLOAT, nullptr);
    }
}

void GpuClothSimulator::discardQueuedSleepStatistics()
{
    for (GLsync& fence : m_sleepStatsFence)
    {
        if (fence != nullptr)
        {
            glDeleteSync(fence);
            fence = nullptr;
        }
    }
    m_sleepStatsQueue.clear();
}

void GpuClothSimulator::dispatchVelocityStats()
{
    const ClothComputeGroup group("ClothCompute::velocityStats");
    m_velocityStatsShader.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS,      m_positionsSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITIES,     m_velocitiesSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_VELOCITY_STATS, m_velocityStatsSSBO);
    m_velocityStatsShader.setUInt("u_particleCount", m_particleCount);
    glDispatchCompute(1, 1, 1);  // One workgroup strides over every particle.
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
}

void GpuClothSimulator::uploadRestPositions()
{
    if (m_restPositionsSSBO == 0) return;
    std::vector<glm::vec4> rest(m_particleCount);
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        rest[i] = glm::vec4(m_initialPositions[i], 0.0f);
    }
    glNamedBufferSubData(m_restPositionsSSBO, 0,
        static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4)), rest.data());
}

void GpuClothSimulator::dispatchNormalsShader(GLuint particleGroups)
{
    m_normalsShader.use();
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_POSITIONS, m_positionsSSBO);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, BIND_NORMALS,   m_normalsSSBO);
    m_normalsShader.setUInt("u_particleCount", m_particleCount);
    m_normalsShader.setUInt("u_gridW",         m_gridW);
    m_normalsShader.setUInt("u_gridH",         m_gridH);
    glDispatchCompute(particleGroups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
}

void GpuClothSimulator::syncBuffersOnly()
{
    // Phase 10.9 Cl2: re-run only the normals shader (positions are
    // assumed already current) and flag the CPU normal mirror dirty so
    // the next getNormals() picks up the refreshed data. Avoids the
    // 100 µs gravity tick that ClothComponent::syncMesh used to inject
    // by calling simulate(0.0001f) just to trigger this dispatch.
    if (!m_initialized || !m_shadersLoaded) return;
    if (m_particleCount == 0) return;

    const GLuint particleGroups = (m_particleCount + 63u) / 64u;
    dispatchNormalsShader(particleGroups);
    m_normalsDirty = true;
}

void GpuClothSimulator::reset()
{
    if (!m_initialized) return;

    // Phase 10.9 Cl5: source the rest pose from `m_initialPositions`, not
    // the live `m_positionMirror`. The mirror is mutated by
    // `setPinPosition` (direct write) and by `readbackPositionsIfDirty`
    // (post-simulate readback), so reading from it would restore the most
    // recent pin move / sim drift instead of the original grid. The
    // snapshot is captured once at `buildInitialGrid()` and refreshed only
    // when the caller explicitly invokes `captureRestPositions()`.
    //
    // Pins stay pinned, each at its target, as in ClothSimulator::reset:
    // nothing re-pins after a reset, so clearing them dropped a curtain off
    // its hooks (3D_E-0777). `m_invMassMirror` already holds 0 for pins and
    // the config's free weight for the rest (3D_E-0630), so it is kept.
    m_positionMirror = m_initialPositions;
    for (uint32_t p : m_pinIndices)
    {
        m_positionMirror[p] = m_pinTargets[p];
    }

    std::vector<glm::vec4> rest(m_particleCount);
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        rest[i] = glm::vec4(m_positionMirror[i], m_invMassMirror[i]);
    }
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4));
    glNamedBufferSubData(m_positionsSSBO,     0, bytes, rest.data());
    glNamedBufferSubData(m_prevPositionsSSBO, 0, bytes, rest.data());

    std::vector<glm::vec4> zeros(m_particleCount, glm::vec4(0.0f));
    glNamedBufferSubData(m_velocitiesSSBO,    0, bytes, zeros.data());

    // The SSBOs now match the mirror, so the next `getPositions()` (no-op
    // readback path, m_positionsDirty == false) returns the reset pose.
    m_pinsDirty      = false;
    m_positionsDirty = false;
    m_normalsDirty   = false;

    // Reset the gust state machine (mirrors ClothSimulator::reset — zero state,
    // preserve the RNG seed so post-reset gust timing is reproducible).
    m_windModel.reset();

    // Clear sleep state, as ClothSimulator::reset does.
    m_sleeping    = false;
    m_sleepFrames = 0;
    discardQueuedSleepStatistics();
}

void GpuClothSimulator::captureRestPositions()
{
    // Phase 10.9 Cl5: snapshot the *current* simulated pose for use by
    // future `reset()` calls. Mirrors `ClothSimulator::captureRestPositions`
    // at `cloth_simulator.cpp:720-722`. If the GPU has run a substep since
    // the last `getPositions()`, refresh the mirror first so the snapshot
    // reflects the on-GPU truth — without this, callers who never queried
    // positions between simulate() and capture would snapshot a stale
    // mirror.
    if (!m_initialized) return;
    readbackPositionsIfDirty();
    m_initialPositions = m_positionMirror;
    uploadRestPositions();  // Cl10: the rest-pose blend targets the new pose.
}

const glm::vec3* GpuClothSimulator::getPositions() const
{
    readbackPositionsIfDirty();
    return m_positionMirror.empty() ? nullptr : m_positionMirror.data();
}

const glm::vec3* GpuClothSimulator::getNormals() const
{
    readbackNormalsIfDirty();
    return m_normalMirror.empty() ? nullptr : m_normalMirror.data();
}

void GpuClothSimulator::readbackPositionsIfDirty() const
{
    if (!m_positionsDirty || m_positionsSSBO == 0) return;

    // SSBO stores vec4 (xyz + w invMass). Stage into the member vec4 buffer,
    // then narrow into the vec3 mirror. This stalls the pipeline — Step 8
    // moves the renderer to draw directly from the SSBO so the per-frame
    // path skips this entirely.
    m_readbackStaging.resize(m_particleCount);
    glGetNamedBufferSubData(
        m_positionsSSBO, 0,
        static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4)),
        m_readbackStaging.data());
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        m_positionMirror[i] = glm::vec3(m_readbackStaging[i]);
    }
    m_positionsDirty = false;
}

void GpuClothSimulator::readbackNormalsIfDirty() const
{
    if (!m_normalsDirty || m_normalsSSBO == 0) return;

    m_readbackStaging.resize(m_particleCount);
    glGetNamedBufferSubData(
        m_normalsSSBO, 0,
        static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4)),
        m_readbackStaging.data());
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        m_normalMirror[i] = glm::vec3(m_readbackStaging[i]);
    }
    m_normalsDirty = false;
}

void GpuClothSimulator::buildInitialGrid(const ClothConfig& config)
{
    // CPU-side scaffolding mirrors what `ClothSimulator::initialize()` builds:
    // a flat XZ grid of particles centered at the origin with the cloth's
    // local-frame "up" along +Y. Topology (indices, UVs) is the same too so
    // the renderer is wholly oblivious to which backend is producing data.
    const uint32_t W = config.width;
    const uint32_t H = config.height;
    const float    s = config.spacing;

    m_positionMirror.resize(m_particleCount);
    m_normalMirror.resize(m_particleCount, glm::vec3(0.0f, 1.0f, 0.0f));
    m_texCoords.resize(m_particleCount);
    m_invMassMirror.assign(m_particleCount, freeInverseMass(m_config));  // All free until pin applied.
    m_pinTargets.assign(m_particleCount, glm::vec3(0.0f));

    const float wMinus1 = static_cast<float>(W - 1);
    const float hMinus1 = static_cast<float>(H - 1);
    for (uint32_t z = 0; z < H; ++z)
    {
        for (uint32_t x = 0; x < W; ++x)
        {
            const uint32_t idx = z * W + x;
            const float fx = (static_cast<float>(x) - wMinus1 * 0.5f) * s;
            const float fz = (static_cast<float>(z) - hMinus1 * 0.5f) * s;
            m_positionMirror[idx] = glm::vec3(fx, 0.0f, fz);
            m_texCoords[idx]      = glm::vec2(static_cast<float>(x) / wMinus1,
                                               static_cast<float>(z) / hMinus1);
        }
    }

    // Two triangles per quad cell, (W-1) * (H-1) cells, 3 indices per triangle.
    m_indices.clear();
    m_indices.reserve((W - 1) * (H - 1) * 6);
    for (uint32_t z = 0; z + 1 < H; ++z)
    {
        for (uint32_t x = 0; x + 1 < W; ++x)
        {
            const uint32_t i0 = z * W + x;
            const uint32_t i1 = z * W + (x + 1);
            const uint32_t i2 = (z + 1) * W + x;
            const uint32_t i3 = (z + 1) * W + (x + 1);
            m_indices.push_back(i0); m_indices.push_back(i2); m_indices.push_back(i1);
            m_indices.push_back(i1); m_indices.push_back(i2); m_indices.push_back(i3);
        }
    }

    // Phase 10.9 Cl5: snapshot the freshly-built grid as the immutable rest
    // pose. `reset()` reads from this; mutations to `m_positionMirror`
    // (setPinPosition, post-simulate readback) leave the snapshot
    // untouched until `captureRestPositions()` explicitly refreshes it.
    m_initialPositions = m_positionMirror;
}

void GpuClothSimulator::createBuffers()
{
    // Positions, prev positions, velocities, normals all use vec4 layout
    // (xyz + w padding / inverse mass) to satisfy std430's vec3-array padding
    // semantics. The w channel is initialised from m_invMassMirror
    // (inverse mass; 0 = pinned).
    std::vector<glm::vec4> initialVec4(m_particleCount);
    for (uint32_t i = 0; i < m_particleCount; ++i)
    {
        initialVec4[i] = glm::vec4(m_positionMirror[i], m_invMassMirror[i]);
    }

    const GLsizeiptr vec4Bytes = static_cast<GLsizeiptr>(m_particleCount * sizeof(glm::vec4));

    m_positionsSSBO.create();
    glNamedBufferStorage(m_positionsSSBO, vec4Bytes, initialVec4.data(),
                         GL_DYNAMIC_STORAGE_BIT);

    m_prevPositionsSSBO.create();
    glNamedBufferStorage(m_prevPositionsSSBO, vec4Bytes, initialVec4.data(),
                         GL_DYNAMIC_STORAGE_BIT);

    // Velocities start at zero.
    std::vector<glm::vec4> zeroVec4(m_particleCount, glm::vec4(0.0f));
    m_velocitiesSSBO.create();
    glNamedBufferStorage(m_velocitiesSSBO, vec4Bytes, zeroVec4.data(),
                         GL_DYNAMIC_STORAGE_BIT);

    // Normals: +Y for the flat starting pose.
    std::vector<glm::vec4> upVec4(m_particleCount, glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    m_normalsSSBO.create();
    glNamedBufferStorage(m_normalsSSBO, vec4Bytes, upVec4.data(),
                         GL_DYNAMIC_STORAGE_BIT);

    // Index buffer: regular triangle list, immutable for the cloth's lifetime.
    const GLsizeiptr indexBytes =
        static_cast<GLsizeiptr>(m_indices.size() * sizeof(uint32_t));
    m_indicesSSBO.create();
    glNamedBufferStorage(m_indicesSSBO, indexBytes, m_indices.data(),
                         /*flags=*/0);  // Immutable.

    // Phase 10.9 Sh4b — per-particle FBM perturbation (FULL tier). Re-uploaded
    // each frame from the wind model's cache; zero-initialised so a stray FULL
    // dispatch before the first precompute is a no-op.
    m_particleWindFbmSSBO.create();
    glNamedBufferStorage(m_particleWindFbmSSBO, vec4Bytes, zeroVec4.data(),
                         GL_DYNAMIC_STORAGE_BIT);

    // Phase 10.9 Cl10 — rest pose for the calm-wind blend (refreshed by
    // captureRestPositions), and the one-vec4 speed / KE sums.
    m_restPositionsSSBO.create();
    glNamedBufferStorage(m_restPositionsSSBO, vec4Bytes, nullptr, GL_DYNAMIC_STORAGE_BIT);
    uploadRestPositions();

    const glm::vec4 zeroStats(0.0f);
    m_velocityStatsSSBO.create();
    glNamedBufferStorage(m_velocityStatsSSBO, sizeof(glm::vec4), &zeroStats,
                         GL_DYNAMIC_STORAGE_BIT);
    // Host-readable, as the renderer's auto-exposure read-back buffers: read
    // from video memory, a driver would queue a GPU copy behind this frame's
    // work and wait for it.
    for (GlBuffer& copy : m_sleepStatsCopy)
    {
        copy.create();
        glNamedBufferStorage(copy, sizeof(glm::vec4), &zeroStats,
                             GL_MAP_READ_BIT | GL_CLIENT_STORAGE_BIT);
    }
}

void GpuClothSimulator::destroyBuffers()
{
    m_positionsSSBO.reset();
    m_prevPositionsSSBO.reset();
    m_velocitiesSSBO.reset();
    m_constraintsSSBO.reset();
    m_dihedralsSSBO.reset();
    m_collidersUBO.reset();
    m_lraSSBO.reset();
    m_normalsSSBO.reset();
    m_indicesSSBO.reset();
    m_trianglesSSBO.reset();
    m_particleWindFbmSSBO.reset();
    m_triangleTurbSSBO.reset();
    m_restPositionsSSBO.reset();
    m_velocityStatsSSBO.reset();
    discardQueuedSleepStatistics();
    for (GlBuffer& copy : m_sleepStatsCopy)
    {
        copy.reset();
    }
    m_initialized = false;
    m_particleCount = 0;
    m_gridW = m_gridH = 0;
    m_positionMirror.clear();
    m_normalMirror.clear();
    m_positionsDirty = false;
    m_normalsDirty   = false;
    m_indices.clear();
    m_texCoords.clear();
    m_constraints.clear();
    m_colourRanges.clear();
    m_constraintCount = 0;
    m_dihedrals.clear();
    m_dihedralColourRanges.clear();
    m_dihedralCount = 0;
    m_triangles.clear();
    m_triangleColourRanges.clear();
    m_triangleCount = 0;
    m_sphereColliders.clear();
    m_planeColliders.clear();
    m_collidersDirty = true;
    m_pinIndices.clear();
    m_pinTargets.clear();
    m_lras.clear();
    m_lraCount = 0;
    m_pinsDirty = false;
    m_invMassMirror.clear();
    m_shadersLoaded = false;  // Shader objects retain GPU state across init cycles.
}

} // namespace Vestige
