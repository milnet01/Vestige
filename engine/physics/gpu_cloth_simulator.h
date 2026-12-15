// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gpu_cloth_simulator.h
/// @brief GPU compute-shader backend for cloth simulation (Phase 9B skeleton).
///
/// Implements `IClothSolverBackend` using SSBOs for particle state. The
/// per-substep work (force accumulation, integration, constraint solving,
/// collision, normal recomputation) lands incrementally over Steps 3–9 of
/// the Phase 9B GPU cloth pipeline — see `docs/phases/phase_09b_gpu_cloth_design.md`.
///
/// **Step 2 scope:** SSBO allocation + teardown only. `simulate()` is a no-op.
/// `getPositions()` / `getNormals()` return a CPU mirror that holds the
/// initial grid state (the skeleton does not move particles). Future steps
/// will dispatch compute shaders and switch the mirror to a lazy GPU→CPU
/// readback per the design doc.
///
/// **Context requirement:** `initialize()` and the destructor MUST run with
/// a current OpenGL 4.5 context. `isSupported()` is the no-context-safe probe
/// for callers (it returns false when no context is current).
#pragma once

#include "physics/cloth_constraint_graph.h"
#include "physics/cloth_solver_backend.h"
#include "physics/cloth_simulator.h"  // For ClothConfig
#include "physics/cloth_wind_model.h"  // Shared gust + FBM/turbulence precompute (Sh4b)
#include "renderer/gl_object.h"
#include "renderer/readback_queue.h"
#include "renderer/shader.h"

#include <algorithm>
#include <glad/gl.h>

#include <string>
#include <vector>

namespace Vestige
{

/// @brief GPU compute-shader cloth solver backend.
class GpuClothSimulator : public IClothSolverBackend
{
public:
    GpuClothSimulator();
    ~GpuClothSimulator() override;

    // Non-copyable — owns GL resources.
    GpuClothSimulator(const GpuClothSimulator&) = delete;
    GpuClothSimulator& operator=(const GpuClothSimulator&) = delete;

    // -- IClothSolverBackend --

    void initialize(const ClothConfig& config, uint32_t seed = 0) override;
    void simulate(float deltaTime) override;
    /// Phase 10.9 Cl2 — re-runs only the normals shader and flags the
    /// CPU mirror dirty. No integrate / wind / collide.
    void syncBuffersOnly() override;
    void reset() override;
    bool isInitialized() const override { return m_initialized; }
    uint32_t getParticleCount() const override { return m_particleCount; }
    const glm::vec3* getPositions() const override;
    const glm::vec3* getNormals() const override;
    const std::vector<uint32_t>& getIndices() const override { return m_indices; }
    const std::vector<glm::vec2>& getTexCoords() const override { return m_texCoords; }
    uint32_t getGridWidth() const override { return m_gridW; }
    uint32_t getGridHeight() const override { return m_gridH; }
    const ClothConfig& getConfig() const override { return m_config; }

    // Live-tuning setters (IClothSolverBackend).
    void setParticleMass(float mass) override;
    void setStretchCompliance(float compliance) override;
    void setShearCompliance(float compliance) override;
    void setBendCompliance(float compliance) override;

    /// @brief Phase 10.9 Cl4 — XPBD compliance for the dihedral bending
    ///        solver. Setter walks `m_dihedrals` updating each constraint's
    ///        `compliance` field then re-uploads the SSBO via
    ///        `glNamedBufferSubData`. Cheaper than rebuilding the dihedral
    ///        graph (which is the colour-grouped construction in
    ///        `buildAndUploadDihedrals`); compliance is the only field that
    ///        changes.
    void setDihedralBendCompliance(float compliance) override;
    float getDihedralBendCompliance() const override { return m_dihedralCompliance; }

    // Constraint-solver convergence accelerator (Phase 10.9 Cl9).
    void setSolverIterations(int iterations) override;
    int getSolverIterations() const override { return m_solverIterations; }
    void setConvergenceMode(ClothConvergenceMode mode) override;
    ClothConvergenceMode getConvergenceMode() const override { return m_convergenceMode; }

    // Settle-down behaviour (Phase 10.9 Cl10), ported from ClothSimulator.
    void setAdaptiveDamping(float factor) override;
    float getAdaptiveDamping() const override { return m_adaptiveDampingFactor; }
    bool isSleeping() const override { return m_sleeping; }
    /// The sleep check judges each frame's kinetic-energy sums once the GPU
    /// has finished them, so up to this many frames after the CPU backend would
    /// (3D_E-1229); a GPU further behind makes `simulate()` wait.
    static constexpr int SLEEP_STATS_SLOTS = 4;

    // Wind (IClothSolverBackend). Gust state and the per-particle FBM live in
    // the shared ClothWindModel (Phase 10.9 Sh4b), so this backend gets the
    // same wind inputs as the CPU ClothSimulator from the same seed; the
    // per-triangle turbulence is the shader twin of the model's loop, equal
    // bit for bit for equal positions (3D_E-1229).
    void setWind(const glm::vec3& direction, float strength) override { m_windModel.setWind(direction, strength); }
    void setWindQuality(ClothWindQuality quality) override { m_windModel.setWindQuality(quality); }
    glm::vec3       getWindVelocity()  const override { return m_windModel.windVelocity(); }
    glm::vec3       getWindDirection() const override { return m_windModel.windDirection(); }
    float           getWindStrength()  const override { return m_windModel.windStrength(); }
    float           getDragCoefficient() const override { return m_windModel.dragCoefficient(); }
    ClothWindQuality getWindQuality()  const override { return m_windModel.windQuality(); }

    /// @brief Phase 10.9 Cl5 — refreshes the immutable rest-pose snapshot
    ///        used by `reset()`. Forces a SSBO→mirror readback first so the
    ///        snapshot reflects the *current* simulated state, not the
    ///        previous-frame mirror, then copies the mirror into
    ///        `m_initialPositions`. Mirrors `ClothSimulator::captureRestPositions`
    ///        at `cloth_simulator.cpp:714`. Pre-Cl5 this was a `{}` stub
    ///        and `reset()` re-uploaded the mutable mirror, so free
    ///        particles snapped to their last simulated shape.
    void captureRestPositions() override;

    // -- GPU backend extras --

    /// @brief Sets the directory containing the cloth_*.comp.glsl shaders.
    /// Must be called before `initialize()` for the GPU dispatch to engage;
    /// otherwise `simulate()` falls back to a no-op (the integration /
    /// wind shaders won't load).
    void setShaderPath(const std::string& path);

    /// @brief True once the wind + integrate compute shaders have loaded.
    /// Independent of `isInitialized()`: SSBOs may exist while shaders
    /// haven't loaded (e.g. asset path not set or shader compile failure),
    /// in which case `simulate()` cannot move particles.
    bool hasShaders() const { return m_shadersLoaded; }

    /// @brief Sets per-frame wind drag coefficient (matches CPU path).
    void setDragCoefficient(float drag) override { m_windModel.setDragCoefficient(drag); }

    /// @brief Sets a raw wind velocity vector. Decomposed into the model's
    ///        direction × strength so `getWindVelocity()` round-trips.
    void setWindVelocity(const glm::vec3& v) { m_windModel.setWind(v, glm::length(v)); }

    /// @brief Sets per-step velocity damping (0 = none, 0.99 = heavy).
    void setDamping(float damping) override
    {
        m_damping = std::max(0.0f, std::min(damping, 1.0f));  // As on the CPU.
        m_config.damping = m_damping;
    }

    /// @brief Probes the current GL context for compute-shader support.
    /// @return true if GL ≥ 4.3 with compute + SSBO; false otherwise (or no context).
    static bool isSupported();

    /// @brief SSBO / UBO binding indices match the contract in the design doc § 4.
    enum BufferBinding : GLuint
    {
        BIND_POSITIONS         = 0,
        BIND_PREV_POSITIONS    = 1,
        BIND_VELOCITIES        = 2,
        BIND_COLLIDERS_UBO     = 3,
        BIND_CONSTRAINTS       = 4,
        BIND_DIHEDRALS         = 5,
        BIND_NORMALS           = 6,
        BIND_INDICES           = 7,
        BIND_LRAS              = 8,
        BIND_TRIANGLES         = 9,  ///< Phase 10.9 Sh4a — per-triangle wind-drag records.
        BIND_PARTICLE_WIND_FBM = 10, ///< Phase 10.9 Sh4b — per-particle FBM perturbation (FULL).
        BIND_TRIANGLE_TURB     = 11, ///< Phase 10.9 Sh4b — per-triangle turbulence factor (FULL).
        BIND_REST_POSITIONS    = 12, ///< Phase 10.9 Cl10 — rest pose for the calm-wind blend.
        BIND_VELOCITY_STATS    = 13, ///< Phase 10.9 Cl10 — free-particle speed² / KE / count sums.
    };

    // -- Pin mutators (Step 9) --

    /// @brief Pins a particle to a fixed world-space position.
    /// @return true if pinned, false if @a index is out of bounds.
    bool pinParticle(uint32_t index, const glm::vec3& worldPos) override;

    /// @brief Unpins a particle (restores inverse mass).
    void unpinParticle(uint32_t index) override;

    /// @brief Moves an already-pinned particle to a new world-space position.
    void setPinPosition(uint32_t index, const glm::vec3& worldPos) override;

    /// @brief Returns true if the given particle is currently pinned.
    bool isParticlePinned(uint32_t index) const override;

    /// @brief Number of pinned particles.
    uint32_t getPinnedCount() const override { return static_cast<uint32_t>(m_pinIndices.size()); }

    /// @brief Rebuilds the LRA tether set from the current pin set + positions.
    /// Call after all pins are finalised. No-op if there are no pins.
    void rebuildLRA() override;

    /// @brief Number of LRA constraints currently active.
    uint32_t getLraCount() const { return m_lraCount; }

    // -- Collider mutators (Step 7) --

    /// @brief Adds a sphere collider. World-space center + positive radius.
    void addSphereCollider(const glm::vec3& center, float radius) override;

    /// @brief Removes all sphere colliders.
    void clearSphereColliders() override;

    /// @brief Adds a half-space plane collider. Normal auto-normalised; offset is along normal.
    /// @return true if added, false if normal was zero-length.
    bool addPlaneCollider(const glm::vec3& normal, float offset) override;

    /// @brief Removes all plane colliders.
    void clearPlaneColliders() override;

    /// @brief Sets the world-space Y of the ground plane. Particles stay at or above.
    void setGroundPlane(float worldY) override;

    /// @brief Returns the current ground plane Y.
    float getGroundPlane() const override { return m_groundY; }

    // Cylinder / box / mesh colliders are CPU-only (Phase 9B design doc § 9).
    // GPU backend logs a one-time warning and drops them so callers driving
    // the same code path don't have to special-case which backend is active.
    void addCylinderCollider(const glm::vec3& base, float radius, float height) override;
    void clearCylinderColliders() override;
    void addBoxCollider(const glm::vec3& min, const glm::vec3& max) override;
    void clearBoxColliders() override;

    /// @brief Sets the collision margin (default 0.015 m). Pushes particles `surface + margin`.
    void setCollisionMargin(float margin);

    /// @brief Returns the current collision margin.
    float getCollisionMargin() const { return m_collisionMargin; }

    /// @brief Phase 10.9 Sh3 — Coulomb friction coefficients uploaded to the
    /// Colliders UBO so `cloth_collision.comp.glsl` can apply tangential
    /// friction at every contact (ground / sphere / plane). Negative inputs
    /// clamp to zero. Defaults match the CPU `ClothSimulator` (0.4 / 0.3).
    void setFriction(float staticCoeff, float kineticCoeff) override;
    float getStaticFriction() const override { return m_staticFriction; }
    float getKineticFriction() const override { return m_kineticFriction; }

    /// @brief Number of sphere colliders currently active.
    uint32_t getSphereColliderCount() const { return static_cast<uint32_t>(m_sphereColliders.size()); }

    /// @brief Number of plane colliders currently active.
    uint32_t getPlaneColliderCount() const { return static_cast<uint32_t>(m_planeColliders.size()); }

    GLuint getPositionsSSBO() const { return m_positionsSSBO; }
    GLuint getPrevPositionsSSBO() const { return m_prevPositionsSSBO; }
    GLuint getVelocitiesSSBO() const { return m_velocitiesSSBO; }
    GLuint getConstraintsSSBO() const { return m_constraintsSSBO; }
    GLuint getDihedralsSSBO() const { return m_dihedralsSSBO; }
    GLuint getNormalsSSBO() const { return m_normalsSSBO; }
    GLuint getIndicesSSBO()   const { return m_indicesSSBO; }
    GLuint getTrianglesSSBO() const { return m_trianglesSSBO; }  ///< Phase 10.9 Sh4a.
    /// One float per triangle, original order: the FULL tier's turbulence.
    GLuint getTriangleTurbulenceSSBO() const { return m_triangleTurbSSBO; }

    /// @brief Number of distance constraints (stretch + shear + bend) generated by initialize().
    uint32_t getConstraintCount() const override { return m_constraintCount; }

    /// @brief Number of dihedral bending constraints generated by initialize().
    uint32_t getDihedralCount() const { return m_dihedralCount; }

    /// @brief Number of colours produced by greedy graph colouring of the distance constraints.
    uint32_t getColourCount() const { return static_cast<uint32_t>(m_colourRanges.size()); }

    /// @brief Number of colours produced by greedy colouring of the dihedral constraint graph.
    uint32_t getDihedralColourCount() const { return static_cast<uint32_t>(m_dihedralColourRanges.size()); }

    /// @brief Phase 10.9 Sh4a — number of colour groups from greedy triangle
    ///        colouring. Each colour is one dispatch in the per-triangle drag pass.
    uint32_t getTriangleColourCount() const { return static_cast<uint32_t>(m_triangleColourRanges.size()); }

    /// @brief Number of XPBD substeps per simulate() call (default 10).
    void setSubsteps(int substeps) override;
    int  getSubsteps() const { return m_substeps; }

private:
    void createBuffers();
    void destroyBuffers();
    void buildInitialGrid(const ClothConfig& config);
    void buildAndUploadConstraints(const ClothConfig& config);
    void buildAndUploadDihedrals(const ClothConfig& config);
    void buildAndUploadTriangles(); ///< Phase 10.9 Sh4a — triangle colour-groups for wind drag.
    void uploadCollidersIfDirty();
    void uploadPinsIfDirty();
    void uploadCompliancesIfDirty();
    /// Clears the sleep state; every pin edit calls it (3D_E-0753).
    void wakeForPinEdit();
    void loadShadersIfNeeded();
    void readbackPositionsIfDirty() const;
    void readbackNormalsIfDirty() const;
    /// Phase 10.9 Cl2 — dispatch only the cloth_normals compute shader.
    /// Shared by `simulate()` and `syncBuffersOnly()`.
    void dispatchNormalsShader(GLuint particleGroups);
    /// Phase 10.9 Cl10 — sum speed², kinetic energy and the free-particle
    /// count into `m_velocityStatsSSBO` (one workgroup, no readback).
    void dispatchVelocityStats();
    /// Judges every earlier frame's sums the GPU has finished, then queues this
    /// frame's, so `simulate()` waits for no GPU work (3D_E-1229).
    void queueSleepStatistics();
    /// Judges finished copies oldest first. With @p waitForOldest it waits for
    /// the oldest copy: only when the ring is full.
    void judgeFinishedSleepStatistics(bool waitForOldest);
    /// The sleep state machine, given one frame's speed / KE / count sums
    /// and that frame's gust strength.
    void judgeSleep(const glm::vec4& stats, float gust);
    /// Drops a queued, unjudged copy of the sums: a pin edit, a reset, a
    /// teardown, or entering sleep makes it stale.
    void discardQueuedSleepStatistics();
    /// Phase 10.9 Cl10 — copy `m_initialPositions` into the rest-pose SSBO.
    void uploadRestPositions();

    bool m_initialized = false;
    uint32_t m_particleCount = 0;
    uint32_t m_gridW = 0;
    uint32_t m_gridH = 0;

    // CPU mirror. Step 3 onward: marked dirty whenever `simulate()` runs;
    // `getPositions()` / `getNormals()` lazily refresh via glGetNamedBufferSubData
    // before returning. Once Step 8 wires the renderer to read SSBOs directly,
    // most frames will skip the readback entirely.
    mutable std::vector<glm::vec3> m_positionMirror;
    mutable std::vector<glm::vec3> m_normalMirror;
    mutable bool m_positionsDirty = false;
    mutable bool m_normalsDirty   = false;
    /// The SSBOs hold vec4s; both read-backs stage through this one buffer,
    /// kept so a per-frame read-back does not allocate.
    mutable std::vector<glm::vec4> m_readbackStaging;
    std::vector<uint32_t> m_indices;
    std::vector<glm::vec2> m_texCoords;
    std::vector<float>    m_invMassMirror;  ///< Inverse mass; 0 = pinned, free = 1 / particleMass. Source of truth for pin state.

    /// @brief Phase 10.9 Cl5 — immutable rest-pose snapshot consumed by
    ///        `reset()`. Captured at the end of `buildInitialGrid()` and
    ///        refreshable via `captureRestPositions()`. Decouples reset
    ///        from `m_positionMirror`, which `setPinPosition` and
    ///        `readbackPositionsIfDirty` both mutate. Mirrors the CPU
    ///        backend's `m_initialPositions` at `cloth_simulator.h:344`.
    std::vector<glm::vec3> m_initialPositions;

    // SSBOs (named to mirror BufferBinding enum).
    GlBuffer m_positionsSSBO;
    GlBuffer m_prevPositionsSSBO;
    GlBuffer m_velocitiesSSBO;
    GlBuffer m_constraintsSSBO;
    GlBuffer m_dihedralsSSBO;
    GlBuffer m_normalsSSBO;
    GlBuffer m_indicesSSBO;
    GlBuffer m_collidersUBO;
    GlBuffer m_lraSSBO;

    // Constraint-solver convergence accelerator (Cl9). Default 1 / None =
    // pre-Cl9 behaviour (one coloured-GS sweep per substep, bit-for-bit).
    int                  m_solverIterations = 1;
    ClothConvergenceMode m_convergenceMode  = ClothConvergenceMode::None;

    // Distance constraint graph + colouring.
    std::vector<GpuConstraint> m_constraints;
    std::vector<ColourRange>   m_colourRanges;
    uint32_t                    m_constraintCount = 0;

    // Dihedral constraint graph + colouring.
    std::vector<GpuDihedralConstraint> m_dihedrals;
    std::vector<ColourRange>           m_dihedralColourRanges;
    uint32_t                            m_dihedralCount = 0;

    // Phase 10.9 Sh4a — triangle wind-drag records + colouring.
    std::vector<GpuTriangle>   m_triangles;
    std::vector<ColourRange>   m_triangleColourRanges;
    uint32_t                    m_triangleCount = 0;
    GlBuffer                      m_trianglesSSBO;

    // Phase 10.9 Sh4b — FULL-tier wind: per-particle FBM + per-triangle
    // turbulence, consumed every substep. The shared wind model fills the FBM
    // cache each frame and it is uploaded; cloth_wind_turbulence writes the
    // turbulence from the GPU positions (3D_E-1229). `m_fbmUploadScratch`
    // packs the model's vec3 perturbation into std430 vec4 without a per-frame
    // allocation.
    GlBuffer                      m_particleWindFbmSSBO;
    GlBuffer                      m_triangleTurbSSBO;
    std::vector<glm::vec4>      m_fbmUploadScratch;

    // Compute shaders.
    Shader m_windShader;
    Shader m_windDragShader;  ///< Phase 10.9 Sh4a — per-triangle aerodynamic drag.
    Shader m_windFbmShader;   ///< Phase 10.9 Sh4b — per-particle FBM perturbation (FULL).
    Shader m_windTurbulenceShader;  ///< Per-triangle turbulence (FULL), 3D_E-1229.
    Shader m_integrateShader;
    Shader m_constraintsShader;
    Shader m_dihedralShader;
    Shader m_collisionShader;
    Shader m_normalsShader;
    Shader m_lraShader;
    Shader m_velocityShader;  ///< Phase 10.9 Cl10 — substep-end velocity recovery.
    Shader m_velocityStatsShader;  ///< Phase 10.9 Cl10 — speed / KE reduction.
    bool m_shadersLoaded = false;
    std::string m_shaderPath;

    // Collider state (CPU-mirror; uploaded to UBO when dirty).
    static constexpr int MAX_GPU_SPHERE_COLLIDERS = MAX_SPHERE_COLLIDERS;
    static constexpr int MAX_GPU_PLANE_COLLIDERS  = MAX_PLANE_COLLIDERS;
    std::vector<glm::vec4> m_sphereColliders;   // xyz=center, w=radius
    std::vector<glm::vec4> m_planeColliders;    // xyz=normal, w=offset
    float m_groundY         = -1000.0f;
    float m_collisionMargin = 0.015f;
    float m_staticFriction  = 0.4f;   ///< Phase 10.9 Sh3 — matches CPU default.
    float m_kineticFriction = 0.3f;   ///< Phase 10.9 Sh3 — matches CPU default.
    bool  m_collidersDirty  = true;

    // Pin + LRA state (Step 9). `m_pinIndices` lists pinned particle indices
    // (appended by pinParticle). `m_invMassMirror` (0 = pinned) is the
    // source of truth for pinned-vs-free; the GPU positions SSBO is
    // re-uploaded when pin state changes.
    std::vector<uint32_t>           m_pinIndices;
    /// Where each pinned particle is held, indexed by particle (last
    /// `pinParticle` / `setPinPosition`). `reset()` puts pins back here, as
    /// the CPU backend's `PinConstraint::position` does (3D_E-0777).
    std::vector<glm::vec3>          m_pinTargets;
    std::vector<GpuLraConstraint>   m_lras;
    uint32_t                         m_lraCount      = 0;
    bool                             m_pinsDirty     = false;

    // Per-frame parameters (uniforms uploaded inside simulate()).
    glm::vec3 m_gravity      = glm::vec3(0.0f, -9.81f, 0.0f);
    float     m_damping      = 0.01f;

    // Settle-down state (Phase 10.9 Cl10), mirroring ClothSimulator.
    // Reductions run on the GPU; the sleep decision is a CPU branch on one
    // read-back vec4 (docs/phases/phase_10_9_cloth_gpu_parity_design.md).
    GlBuffer m_restPositionsSSBO;
    GlBuffer m_velocityStatsSSBO;  ///< One vec4: x = sum speed², y = sum KE, z = free count.
    /// The sleep check reads each frame's sums once the GPU has finished them
    /// (3D_E-1229): a frame copies them into a ring slot behind a fence, and
    /// later frames judge the finished slots in order. Only a GPU a whole ring
    /// behind makes a frame wait, for the oldest slot.
    GlBuffer      m_sleepStatsCopy[SLEEP_STATS_SLOTS];
    GLsync        m_sleepStatsFence[SLEEP_STATS_SLOTS] = {};
    float         m_sleepStatsGust[SLEEP_STATS_SLOTS]  = {};  ///< Gust when each copy was taken.
    ReadbackQueue m_sleepStatsQueue{SLEEP_STATS_SLOTS};
    float  m_adaptiveDampingFactor = 0.0f;
    bool   m_sleeping              = false;
    int    m_sleepFrames           = 0;

    // Wind state machine + FBM precompute, shared with the CPU backend so both
    // get identical gust and FBM inputs from the same seed (Sh4b).
    ClothWindModel m_windModel;
    /// @brief Phase 10.9 Cl4 — current dihedral compliance, mirroring the
    /// CPU default (`kDefaultDihedralBendCompliance`). Initial value picked at
    /// `buildAndUploadDihedrals`; runtime changes go through
    /// `setDihedralBendCompliance` which re-uploads the SSBO.
    float     m_dihedralCompliance = kDefaultDihedralBendCompliance;
    int       m_substeps     = 10;        ///< XPBD substeps per simulate(); matches CPU default.

    // Cached ClothConfig returned by getConfig(); updated when live-tuning
    // setters mutate the canonical values. Lives here so `getConfig()` can
    // return a stable reference without reconstructing.
    ClothConfig m_config;

    // Set by the stretch, shear and bend compliance setters; the next
    // `simulate()` rewrites the constraints SSBO (uploadCompliancesIfDirty).
    bool m_compliancesDirty = false;
};

} // namespace Vestige
