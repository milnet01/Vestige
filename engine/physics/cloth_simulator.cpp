// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cloth_simulator.cpp
/// @brief XPBD cloth simulation implementation.
#include "physics/cloth_simulator.h"
#include "physics/cloth_mesh_collider.h"
#include "core/logger.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace Vestige
{

/// @brief Fast inverse square root (Quake III style) with one Newton-Raphson iteration.
static float fastInvSqrt(float x)
{
    float xhalf = 0.5f * x;
    uint32_t i;
    std::memcpy(&i, &x, sizeof(uint32_t));
    i = 0x5f3759df - (i >> 1);
    std::memcpy(&x, &i, sizeof(uint32_t));
    x *= 1.5f - xhalf * x * x;  // Newton-Raphson iteration
    return x;
}

/// @brief Fast acos approximation (max error ~0.017 rad / ~1 degree).
static float fastAcos(float x)
{
    x = glm::clamp(x, -1.0f, 1.0f);
    float ax = std::abs(x);
    float result = (((-0.0187293f * ax + 0.0742610f) * ax - 0.2121144f) * ax + 1.5707288f);
    result *= std::sqrt(1.0f - ax);
    return (x < 0.0f) ? 3.14159265f - result : result;
}

void ClothSimulator::initialize(const ClothConfig& config, uint32_t seed)
{
    m_config = config;
    m_gridW = config.width;
    m_gridH = config.height;

    // Cap the grid so one cloth cannot take unbounded memory.
    m_gridW = std::min(m_gridW, kMaxClothGridSide);
    m_gridH = std::min(m_gridH, kMaxClothGridSide);
    // getConfig() reports the grid that was built, not the one asked for.
    m_config.width = m_gridW;
    m_config.height = m_gridH;

    // Grid must be at least 2x2 to form triangles and avoid division by zero in UVs/wind
    if (m_gridW < 2 || m_gridH < 2)
    {
        m_initialized = false;
        return;
    }

    // Reject non-positive mass (negative mass would invert gravity)
    if (config.particleMass <= 0.0f)
    {
        m_initialized = false;
        return;
    }

    // Phase 10.9 Slice 17 Cl8 — reject NaN / ±inf on any field that
    // touches per-particle physics. NaN passed the `<= 0.0f` guard above
    // (any comparison with NaN is false) and would poison every inverse
    // mass via `1.0f / NaN = NaN`, propagating to velocity, position,
    // and the mesh upload — a single corrupted ClothConfig field would
    // hide the entire cloth panel as unrenderable. Same applies to inf
    // spacing (zero-area triangles), inf gravity (all positions explode
    // in one substep), and non-finite damping.
    if (!std::isfinite(config.particleMass) ||
        !std::isfinite(config.spacing)      || config.spacing <= 0.0f ||
        !std::isfinite(config.damping)      ||
        !std::isfinite(config.gravity.x)    ||
        !std::isfinite(config.gravity.y)    ||
        !std::isfinite(config.gravity.z))
    {
        m_initialized = false;
        return;
    }

    uint32_t count = m_gridW * m_gridH;
    float invMass = 1.0f / config.particleMass;

    // Allocate particle arrays. assign, not resize: resize fills only NEW
    // elements, so a second initialize() kept the old masses (pinned
    // particles stayed at 0), velocities and normals. Old pins and tethers
    // would point at the old grid (lane-07 lead).
    m_positions.assign(count, glm::vec3(0.0f));
    m_prevPositions.assign(count, glm::vec3(0.0f));
    m_velocities.assign(count, glm::vec3(0.0f));
    m_inverseMasses.assign(count, invMass);
    m_originalInverseMasses.assign(count, invMass);
    m_normals.assign(count, glm::vec3(0.0f, 1.0f, 0.0f));
    m_texCoords.assign(count, glm::vec2(0.0f));
    m_pinConstraints.clear();
    m_lraConstraints.clear();

    // Generate grid positions and UVs
    // Grid lies in the XZ plane (Y=0), centered at origin
    float halfW = static_cast<float>(m_gridW - 1) * config.spacing * 0.5f;
    float halfH = static_cast<float>(m_gridH - 1) * config.spacing * 0.5f;

    for (uint32_t z = 0; z < m_gridH; ++z)
    {
        for (uint32_t x = 0; x < m_gridW; ++x)
        {
            uint32_t idx = z * m_gridW + x;
            m_positions[idx] = glm::vec3(
                static_cast<float>(x) * config.spacing - halfW,
                0.0f,
                static_cast<float>(z) * config.spacing - halfH
            );
            m_prevPositions[idx] = m_positions[idx];
            m_texCoords[idx] = glm::vec2(
                static_cast<float>(x) / static_cast<float>(m_gridW - 1),
                static_cast<float>(z) / static_cast<float>(m_gridH - 1)
            );
        }
    }

    // Generate triangle indices (two triangles per grid cell)
    m_indices.clear();
    m_indices.reserve(static_cast<size_t>((m_gridW - 1)) * (m_gridH - 1) * 6);
    for (uint32_t z = 0; z < m_gridH - 1; ++z)
    {
        for (uint32_t x = 0; x < m_gridW - 1; ++x)
        {
            uint32_t tl = z * m_gridW + x;
            uint32_t tr = tl + 1;
            uint32_t bl = (z + 1) * m_gridW + x;
            uint32_t br = bl + 1;

            m_indices.push_back(tl);
            m_indices.push_back(bl);
            m_indices.push_back(tr);

            m_indices.push_back(tr);
            m_indices.push_back(bl);
            m_indices.push_back(br);
        }
    }

    // --- Build constraints ---

    auto addConstraint = [](std::vector<DistanceConstraint>& list,
                            uint32_t i0, uint32_t i1,
                            const std::vector<glm::vec3>& positions,
                            float compliance)
    {
        float rest = glm::length(positions[i0] - positions[i1]);
        list.push_back({i0, i1, rest, compliance});
    };

    m_stretchConstraints.clear();
    m_shearConstraints.clear();
    m_bendConstraints.clear();

    for (uint32_t z = 0; z < m_gridH; ++z)
    {
        for (uint32_t x = 0; x < m_gridW; ++x)
        {
            uint32_t idx = z * m_gridW + x;

            // Structural: right neighbor
            if (x + 1 < m_gridW)
            {
                addConstraint(m_stretchConstraints, idx, idx + 1,
                              m_positions, config.stretchCompliance);
            }
            // Structural: down neighbor
            if (z + 1 < m_gridH)
            {
                addConstraint(m_stretchConstraints, idx, idx + m_gridW,
                              m_positions, config.stretchCompliance);
            }
            // Shear: diagonal down-right
            if (x + 1 < m_gridW && z + 1 < m_gridH)
            {
                addConstraint(m_shearConstraints, idx, idx + m_gridW + 1,
                              m_positions, config.shearCompliance);
            }
            // Shear: diagonal down-left
            if (x > 0 && z + 1 < m_gridH)
            {
                addConstraint(m_shearConstraints, idx, idx + m_gridW - 1,
                              m_positions, config.shearCompliance);
            }
            // Bend: skip-one right
            if (x + 2 < m_gridW)
            {
                addConstraint(m_bendConstraints, idx, idx + 2,
                              m_positions, config.bendCompliance);
            }
            // Bend: skip-one down
            if (z + 2 < m_gridH)
            {
                addConstraint(m_bendConstraints, idx, idx + 2 * m_gridW,
                              m_positions, config.bendCompliance);
            }
        }
    }

    // Build dihedral bending constraints from the triangle mesh
    buildDihedralConstraints();

    // Snapshot initial state for reset()
    m_initialPositions = m_positions;

    // Initialize constraint ordering (will sort when pins are set)
    m_constraintsSorted = false;
    m_particleDepth.clear();

    // Seed the wind model's gust state machine (calm opening period so the
    // curtain hangs straight before the first gust).
    m_windModel.seedAndInit(seed);
    m_sleeping = false;
    m_sleepFrames = 0;

    m_initialized = true;
}

void ClothSimulator::simulate(float deltaTime)
{
    if (!m_initialized || deltaTime <= 0.0f)
    {
        return;
    }

    // Advance elapsed time + gust state even when sleeping — need to detect
    // when wind returns.
    m_windModel.advance(deltaTime);

    // Sleep check: if cloth is sleeping and wind is calm, skip simulation
    if (m_sleeping)
    {
        if (m_windModel.gustCurrent() > 0.1f)
        {
            // Wind returned — wake up
            m_sleeping = false;
            m_sleepFrames = 0;
        }
        else
        {
            return;  // Still sleeping, skip simulation
        }
    }

    // Sort constraints by depth from pins (once, after pins are set)
    if (!m_constraintsSorted && !m_pinConstraints.empty())
    {
        sortConstraintsByDepth();
    }

    int substeps = std::clamp(m_config.substeps, 1, MAX_SUBSTEPS);

    float dtSub = deltaTime / static_cast<float>(substeps);

    // Adaptive damping: compute average speed for this frame (use squared length
    // to avoid sqrt per particle; take sqrt of the average instead)
    float adaptiveDamp = 0.0f;
    if (m_adaptiveDampingFactor > 0.0f)
    {
        float totalSpeed2 = 0.0f;
        uint32_t freeParticles = 0;
        for (size_t i = 0; i < m_velocities.size(); ++i)
        {
            if (m_inverseMasses[i] > 0.0f)
            {
                totalSpeed2 += glm::dot(m_velocities[i], m_velocities[i]);
                ++freeParticles;
            }
        }
        float avgSpeed = (freeParticles > 0)
            ? std::sqrt(totalSpeed2 / static_cast<float>(freeParticles))
            : 0.0f;
        adaptiveDamp = m_adaptiveDampingFactor * avgSpeed;
    }

    // Pre-compute noise-dependent wind data once (constant across substeps)
    m_windModel.precompute(m_gridW, m_gridH, m_positions, m_inverseMasses, m_indices);

    for (int s = 0; s < substeps; ++s)
    {
        uint32_t count = static_cast<uint32_t>(m_positions.size());

        // 1. Apply external forces (gravity + wind + rest spring) to velocities
        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;  // Pinned particle
            }
            m_velocities[i] += m_config.gravity * dtSub;

            // (Rest pose correction is applied post-solve via position blending,
            // not here as a velocity force. See step 8 below.)
        }
        applyWind(dtSub);

        // 2. Velocity clamping: cap particle speed so it cannot travel further
        // than the collision margin in one substep. Prevents tunneling through
        // thin colliders at high velocities. (Bridson et al., Stanford)
        {
            float maxSpeed = kClothMaxTravelPerSubstep / dtSub;
            float maxSpeed2 = maxSpeed * maxSpeed;
            for (uint32_t i = 0; i < count; ++i)
            {
                if (m_inverseMasses[i] <= 0.0f) continue;
                float speed2 = glm::dot(m_velocities[i], m_velocities[i]);
                if (speed2 > maxSpeed2)
                {
                    m_velocities[i] *= maxSpeed * fastInvSqrt(speed2);
                }
            }
        }

        // 3. Predict positions from updated velocities
        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }
            m_prevPositions[i] = m_positions[i];
            m_positions[i] += m_velocities[i] * dtSub;
        }

        // 3. Solve constraints (Gauss-Seidel XPBD with Rayleigh damping)
        // The dtSub is passed to the solver for XPBD Rayleigh damping (gamma term).
        // Cl9: the constraint sweep runs `m_solverIterations` times per
        // substep (default 1 = pre-Cl9 behaviour). The CPU's sequential
        // Gauss-Seidel already converges in one sweep, so extra iterations are
        // plain re-sweeps for API parity with the GPU accelerator — there is no
        // Chebyshev combine on the CPU path.
        for (int solverIt = 0; solverIt < m_solverIterations; ++solverIt)
        {
            for (auto& c : m_stretchConstraints)
            {
                solveDistanceConstraint(c, c.compliance, dtSub);
            }
            for (auto& c : m_shearConstraints)
            {
                solveDistanceConstraint(c, c.compliance, dtSub);
            }
            for (auto& c : m_bendConstraints)
            {
                solveDistanceConstraint(c, c.compliance, dtSub);
            }
            for (auto& c : m_dihedralConstraints)
            {
                solveDihedralConstraint(c, dtSub);
            }
        }

        // 5. Solve pin constraints
        solvePinConstraints();

        // Phase 10.9 Pe9: rebuild the self-collision spatial hash once
        // per substep, not once per `applyCollisions` call. The two
        // `applyCollisions` passes below previously each rebuilt the
        // hash, doubling the broad-phase cost. Within a single substep
        // particle motion is bounded by `dtSub × max-velocity`, well
        // below the hash's cell size (2 × selfCollisionDist), so the
        // hash from the start of the substep remains a valid broad-phase
        // candidate set for the second pass — narrow-phase still uses
        // live positions for the actual distance check, so no false
        // positives.
        rebuildSelfCollisionHashIfEnabled();

        // 6. Apply collisions (first pass — after constraint solving)
        applyCollisions();

        // 5b. Re-solve pins after collision (collision may have moved pinned particles)
        solvePinConstraints();

        // 5c. Apply collisions again (second pass — constraints may have pushed
        // particles back inside colliders during step 3. Two passes catches most
        // constraint-vs-collider conflicts without the cost of iterating further.)
        applyCollisions();

        // 5d. Long Range Attachment: prevent cumulative drift from pins. After
        // the collisions, as on the GPU, so the substep ends on the tether:
        // where a collider and a tether disagree the tether wins, and a
        // friction stick cannot cancel the pull back (3D_E-0875).
        solveLRAConstraints();

        // 6. Post-solve rest pose blending: gently guide particles toward their
        // initial straight-hanging positions when wind is calm. Only active for
        // cloth with LRA constraints (hanging curtains/veils) — taut panels like
        // fence walls don't need this and it would fight their natural wind bowing.
        {
            float restBlend = 1.0f - m_windModel.gustCurrent();
            if (restBlend > 0.01f && !m_lraConstraints.empty())
            {
                // Blend factor per substep. Keep small so wind can still
                // displace the cloth noticeably. At the default 10 substeps/frame,
                // 0.015 per substep ≈ 14% correction toward rest per frame.
                float blend = 0.015f * restBlend;
                for (uint32_t i = 0; i < count; ++i)
                {
                    if (m_inverseMasses[i] <= 0.0f) continue;
                    m_positions[i] = glm::mix(m_positions[i], m_initialPositions[i], blend);
                }
            }
        }

        // 7. Update velocities and apply damping (base + adaptive)
        float effectiveDamping = std::min(m_config.damping + adaptiveDamp, 0.95f);
        float dampFactor = 1.0f - effectiveDamping;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                m_velocities[i] = glm::vec3(0.0f);
                continue;
            }
            // This overwrites every velocity edit applyCollisions made above
            // (inward-velocity removal, self-collision damping). Only the
            // position change survives into the next substep, which is why
            // friction is a position correction there.
            m_velocities[i] = (m_positions[i] - m_prevPositions[i]) / dtSub;
            m_velocities[i] *= dampFactor;
        }
    }

    // --- Sleep detection ---
    // Track average kinetic energy per particle. When it drops below the
    // threshold for several consecutive frames, freeze the cloth.
    float totalKE = 0.0f;
    uint32_t freeCount = 0;
    uint32_t count = static_cast<uint32_t>(m_positions.size());
    for (uint32_t i = 0; i < count; ++i)
    {
        if (m_inverseMasses[i] <= 0.0f) continue;
        float speed2 = glm::dot(m_velocities[i], m_velocities[i]);
        float mass = 1.0f / m_inverseMasses[i];
        totalKE += 0.5f * mass * speed2;
        ++freeCount;
    }

    // All-pinned cloth has no free particles — skip sleep detection entirely
    if (freeCount == 0)
    {
        recomputeNormals();
        return;
    }

    float avgKE = totalKE / static_cast<float>(freeCount);
    if (avgKE < m_config.sleepThreshold && m_windModel.gustCurrent() < 0.05f)
    {
        ++m_sleepFrames;
        if (m_sleepFrames >= CLOTH_SLEEP_FRAME_COUNT)
        {
            m_sleeping = true;
            // Zero all velocities for a clean rest state
            for (uint32_t i = 0; i < count; ++i)
            {
                m_velocities[i] = glm::vec3(0.0f);
            }
        }
    }
    else
    {
        m_sleepFrames = 0;
    }

    // Recompute normals for rendering
    recomputeNormals();
}

uint32_t ClothSimulator::getParticleCount() const
{
    return static_cast<uint32_t>(m_positions.size());
}

const glm::vec3* ClothSimulator::getPositions() const
{
    return m_positions.empty() ? nullptr : m_positions.data();
}

const glm::vec3* ClothSimulator::getNormals() const
{
    return m_normals.empty() ? nullptr : m_normals.data();
}

uint32_t ClothSimulator::getGridWidth() const
{
    return m_gridW;
}

uint32_t ClothSimulator::getGridHeight() const
{
    return m_gridH;
}

const std::vector<uint32_t>& ClothSimulator::getIndices() const
{
    return m_indices;
}

const std::vector<glm::vec2>& ClothSimulator::getTexCoords() const
{
    return m_texCoords;
}

// --- Pin constraints ---

bool ClothSimulator::pinParticle(uint32_t index, const glm::vec3& worldPos)
{
    if (index >= m_positions.size())
    {
        return false;
    }

    m_inverseMasses[index] = 0.0f;
    m_positions[index] = worldPos;
    m_prevPositions[index] = worldPos;
    m_velocities[index] = glm::vec3(0.0f);
    wakeForPinEdit();

    // Check if already pinned — update position
    for (auto& pin : m_pinConstraints)
    {
        if (pin.index == index)
        {
            pin.position = worldPos;
            return true;
        }
    }

    m_pinConstraints.push_back({index, worldPos});
    m_constraintsSorted = false;  // Re-sort on next simulate
    return true;
}

void ClothSimulator::unpinParticle(uint32_t index)
{
    if (index >= m_positions.size())
    {
        return;
    }

    m_inverseMasses[index] = m_originalInverseMasses[index];
    wakeForPinEdit();

    m_pinConstraints.erase(
        std::remove_if(m_pinConstraints.begin(), m_pinConstraints.end(),
            [index](const PinConstraint& p) { return p.index == index; }),
        m_pinConstraints.end()
    );
    m_constraintsSorted = false;  // Re-sort on next simulate
}

void ClothSimulator::setPinPosition(uint32_t index, const glm::vec3& worldPos)
{
    for (auto& pin : m_pinConstraints)
    {
        if (pin.index == index)
        {
            pin.position = worldPos;
            m_positions[index] = worldPos;
            wakeForPinEdit();
            return;
        }
    }
}

// A pin edit changes what the rest of the cloth should do, so a sleeping cloth
// must resume simulating or it ignores the edit until a gust (3D_E-0753).
void ClothSimulator::wakeForPinEdit()
{
    m_sleeping = false;
    m_sleepFrames = 0;
}

bool ClothSimulator::isParticlePinned(uint32_t index) const
{
    if (index >= m_inverseMasses.size())
    {
        return false;
    }
    return m_inverseMasses[index] <= 0.0f;
}

// --- Collision ---

void ClothSimulator::addSphereCollider(const glm::vec3& center, float radius)
{
    // No sphere unless the radius is positive and finite (NaN included), as
    // GpuClothSimulator. A 1 mm clamp kept an unseen collider that still
    // acted at the collision margin (lane-07 lead).
    if (!(radius > 0.0f) || !std::isfinite(radius))
    {
        return;
    }
    if (m_sphereColliders.size() >= static_cast<size_t>(MAX_SPHERE_COLLIDERS))
    {
        Logger::warning("[ClothSimulator] sphere collider cap reached ("
                        + std::to_string(MAX_SPHERE_COLLIDERS) + "); dropping this one");
        return;
    }
    m_sphereColliders.push_back({center, radius});
}

void ClothSimulator::clearSphereColliders()
{
    m_sphereColliders.clear();
}

void ClothSimulator::setGroundPlane(float height)
{
    m_groundPlaneY = height;
}

float ClothSimulator::getGroundPlane() const
{
    return m_groundPlaneY;
}

bool ClothSimulator::addPlaneCollider(const glm::vec3& normal, float offset)
{
    float len = glm::length(normal);
    if (len < 1e-7f) return false;
    if (m_planeColliders.size() >= static_cast<size_t>(MAX_PLANE_COLLIDERS))
    {
        Logger::warning("[ClothSimulator] plane collider cap reached ("
                        + std::to_string(MAX_PLANE_COLLIDERS) + "); dropping this one");
        return false;
    }
    m_planeColliders.push_back({normal / len, offset});
    return true;
}

void ClothSimulator::clearPlaneColliders()
{
    m_planeColliders.clear();
}

void ClothSimulator::addCylinderCollider(const glm::vec3& base, float radius, float height)
{
    if (m_cylinderColliders.size() >= static_cast<size_t>(MAX_CYLINDER_COLLIDERS))
    {
        Logger::warning("[ClothSimulator] cylinder collider cap reached; dropping this one");
        return;
    }
    m_cylinderColliders.push_back({base, std::max(0.0f, radius), std::max(0.0f, height)});
}

void ClothSimulator::clearCylinderColliders()
{
    m_cylinderColliders.clear();
}

void ClothSimulator::addBoxCollider(const glm::vec3& min, const glm::vec3& max)
{
    if (m_boxColliders.size() >= static_cast<size_t>(MAX_BOX_COLLIDERS))
    {
        Logger::warning("[ClothSimulator] box collider cap reached; dropping this one");
        return;
    }
    m_boxColliders.push_back({glm::min(min, max), glm::max(min, max)});
}

void ClothSimulator::clearBoxColliders()
{
    m_boxColliders.clear();
}

// --- Wind ---

void ClothSimulator::setWind(const glm::vec3& direction, float strength)
{
    m_windModel.setWind(direction, strength);
}

void ClothSimulator::setWindQuality(ClothWindQuality quality)
{
    m_windModel.setWindQuality(quality);
}

ClothWindQuality ClothSimulator::getWindQuality() const
{
    return m_windModel.windQuality();
}

void ClothSimulator::setDragCoefficient(float drag)
{
    m_windModel.setDragCoefficient(drag);
}

glm::vec3 ClothSimulator::getWindVelocity() const
{
    return m_windModel.windVelocity();
}

glm::vec3 ClothSimulator::getWindDirection() const
{
    return m_windModel.windDirection();
}

float ClothSimulator::getWindStrength() const
{
    return m_windModel.windStrength();
}

float ClothSimulator::getDragCoefficient() const
{
    return m_windModel.dragCoefficient();
}

// --- Config ---

void ClothSimulator::setSubsteps(int substeps)
{
    m_config.substeps = std::clamp(substeps, 1, MAX_SUBSTEPS);
}

void ClothSimulator::syncBuffersOnly()
{
    // Phase 10.9 Cl2: refresh per-vertex normals from the current
    // positions without integrating gravity / wind / collisions. CPU
    // positions are always up-to-date (no mirror staleness on this
    // backend), so a normals recompute is the only work needed.
    if (m_positions.empty()) return;
    recomputeNormals();
}

const ClothConfig& ClothSimulator::getConfig() const
{
    return m_config;
}

bool ClothSimulator::isInitialized() const
{
    return m_initialized;
}

// --- Reset and live parameter updates ---

void ClothSimulator::reset()
{
    if (!m_initialized)
    {
        return;
    }

    m_positions = m_initialPositions;
    m_prevPositions = m_initialPositions;
    m_velocities.assign(m_velocities.size(), glm::vec3(0.0f));

    // Restore pin positions (pins may have been modified after initialize)
    for (const auto& pin : m_pinConstraints)
    {
        m_positions[pin.index] = pin.position;
        m_prevPositions[pin.index] = pin.position;
    }

    // Reset gust state machine (RNG seed is preserved — matches the pre-Sh4b
    // behaviour where reset() zeroed the state but did not reseed).
    m_windModel.reset();

    // Clear sleep state
    m_sleeping = false;
    m_sleepFrames = 0;

    // Re-sort constraints after reset (pins may change)
    m_constraintsSorted = false;

    recomputeNormals();
}

void ClothSimulator::captureRestPositions()
{
    m_initialPositions = m_positions;
}

void ClothSimulator::rebuildLRA()
{
    buildLRAConstraints();
}

void ClothSimulator::buildLRAConstraints()
{
    m_lraConstraints.clear();

    if (m_pinConstraints.empty())
    {
        return;
    }

    // Phase 10.9 Pe8 — uniform 3D-grid bucket of pin positions, queried per
    // free particle with concentric Chebyshev-ring expansion. The previous
    // O(P·N) loop did 16.8M iterations per `rebuildLRA()` at 256² grid with
    // 256 pins (editor "apply preset" hitch); this lookup is O(P · cellsToPin)
    // with `cellsToPin ≈ 27` for typical pin scatter patterns.
    //
    // Correctness invariant: the algorithm produces the *same* nearest-pin
    // assignment as brute force (same pinIndex, same maxDistance) for every
    // non-pinned particle. Tested by `BuildLRAMatchesBruteForceOnDenseScatteredPins_Pe8`.

    const uint32_t pinCount = static_cast<uint32_t>(m_pinConstraints.size());

    // Cell size: 4× particle spacing means a typical bucket spans 16 grid
    // cells in 2D, so most queries find a pin in ring 0 or 1. Floor at a
    // small positive value to guard pathological zero-spacing configs (the
    // initialise validator already rejects spacing == 0; defence in depth).
    const float cellSize = std::max(m_config.spacing * 4.0f, 1e-4f);
    const float invCellSize = 1.0f / cellSize;

    auto cellOf = [&](const glm::vec3& p) -> glm::ivec3
    {
        return glm::ivec3(static_cast<int>(std::floor(p.x * invCellSize)),
                          static_cast<int>(std::floor(p.y * invCellSize)),
                          static_cast<int>(std::floor(p.z * invCellSize)));
    };

    // Pack 3 ints into one int64 key. Cloth grids are well under ±2M cells
    // per axis at any reasonable size, so 21 bits per axis is comfortable.
    auto cellKey = [](const glm::ivec3& c) -> int64_t
    {
        constexpr int64_t mask  = (int64_t(1) << 21) - 1;
        constexpr int64_t bias  = int64_t(1) << 20;  // Centre on 0
        const int64_t cx = (int64_t(c.x) + bias) & mask;
        const int64_t cy = (int64_t(c.y) + bias) & mask;
        const int64_t cz = (int64_t(c.z) + bias) & mask;
        return (cx << 42) | (cy << 21) | cz;
    };

    std::unordered_map<int64_t, std::vector<uint32_t>> buckets;
    buckets.reserve(pinCount);
    for (const auto& pin : m_pinConstraints)
    {
        buckets[cellKey(cellOf(m_positions[pin.index]))].push_back(pin.index);
    }

    const uint32_t count = static_cast<uint32_t>(m_positions.size());
    m_lraConstraints.reserve(count - pinCount);

    for (uint32_t i = 0; i < count; ++i)
    {
        if (m_inverseMasses[i] <= 0.0f)
        {
            continue;  // Skip pinned particles — they don't need tethers
        }

        const glm::vec3 queryPos  = m_positions[i];
        const glm::ivec3 queryCell = cellOf(queryPos);

        float    bestDist2 = std::numeric_limits<float>::max();
        uint32_t bestPin   = 0;
        bool     foundAny  = false;

        // Concentric Chebyshev-ring expansion. After processing ring r, any
        // pin in ring (r+1) or beyond is at least `r * cellSize` away from
        // the query (the closest possible point in a cell at Chebyshev
        // distance r+1 is `r * cellSize` away when the query sits at the
        // boundary of its own cell). Stop once that lower bound exceeds the
        // current best; a pin exactly at it may tie, so equal keeps going.
        //
        // The hard cap on ring index defends against pathological inputs
        // (huge cell spread); the early-exit triggers within a few rings on
        // any realistic cloth.
        constexpr int kMaxRing = 4096;
        for (int r = 0; r < kMaxRing; ++r)
        {
            // Iterate the shell of cells at Chebyshev distance == r.
            for (int dz = -r; dz <= r; ++dz)
            {
                for (int dy = -r; dy <= r; ++dy)
                {
                    for (int dx = -r; dx <= r; ++dx)
                    {
                        // Skip interior — those cells were processed in an earlier ring.
                        const int ax = std::abs(dx);
                        const int ay = std::abs(dy);
                        const int az = std::abs(dz);
                        if (std::max({ax, ay, az}) != r) continue;

                        const auto it = buckets.find(cellKey({queryCell.x + dx,
                                                              queryCell.y + dy,
                                                              queryCell.z + dz}));
                        if (it == buckets.end()) continue;

                        for (uint32_t pinIdx : it->second)
                        {
                            const glm::vec3 diff = queryPos - m_positions[pinIdx];
                            const float    d2   = glm::dot(diff, diff);
                            // An exact tie goes to the lower pin index, as
                            // brute force over pins in index order picks.
                            if (d2 < bestDist2 || (d2 == bestDist2 && pinIdx < bestPin))
                            {
                                bestDist2 = d2;
                                bestPin   = pinIdx;
                                foundAny  = true;
                            }
                        }
                    }
                }
            }

            if (foundAny)
            {
                // Lower bound on any pin in ring (r+1) or further.
                const float outerLower = static_cast<float>(r) * cellSize;
                if (outerLower * outerLower > bestDist2)
                {
                    break;
                }
            }
        }

        if (!foundAny)
        {
            // Defensive fallback — should be unreachable because pinCount > 0
            // at this point and ring-expansion is unbounded by problem size.
            // If hit, fall back to brute force so the constraint is correct
            // rather than missing.
            for (const auto& pin : m_pinConstraints)
            {
                const glm::vec3 diff = queryPos - m_positions[pin.index];
                const float    d2   = glm::dot(diff, diff);
                if (d2 < bestDist2)
                {
                    bestDist2 = d2;
                    bestPin   = pin.index;
                }
            }
        }

        m_lraConstraints.push_back({i, bestPin, std::sqrt(bestDist2)});
    }
}

void ClothSimulator::solveLRAConstraints()
{
    for (const auto& lra : m_lraConstraints)
    {
        const glm::vec3& pinPos = m_positions[lra.pinIndex];
        glm::vec3& pos = m_positions[lra.particleIndex];
        glm::vec3 delta = pos - pinPos;
        float dist = glm::length(delta);

        // Unilateral: only pull back if drifted too far (not if closer)
        if (dist > lra.maxDistance && dist > 1e-7f)
        {
            pos = pinPos + delta * (lra.maxDistance / dist);
        }
    }
}

void ClothSimulator::setParticleMass(float mass)
{
    // NaN fails every comparison, so "mass <= 0" let it through; +inf gave
    // inverse mass 0, which pins every particle (lane-07 lead).
    if (!(mass > 0.0f) || !std::isfinite(mass))
    {
        return;
    }

    m_config.particleMass = mass;
    float invMass = 1.0f / mass;

    for (size_t i = 0; i < m_inverseMasses.size(); ++i)
    {
        // Update the stored original mass for all particles
        m_originalInverseMasses[i] = invMass;
        // Only update active inverse mass for non-pinned particles
        // (pinned particles have m_inverseMasses[i] == 0)
        if (m_inverseMasses[i] > 0.0f)
        {
            m_inverseMasses[i] = invMass;
        }
    }
}

void ClothSimulator::setDamping(float damping)
{
    m_config.damping = std::max(0.0f, std::min(damping, 1.0f));
}

void ClothSimulator::setStretchCompliance(float compliance)
{
    m_config.stretchCompliance = std::max(0.0f, compliance);
    for (auto& c : m_stretchConstraints)
    {
        c.compliance = m_config.stretchCompliance;
    }
}

void ClothSimulator::setShearCompliance(float compliance)
{
    m_config.shearCompliance = std::max(0.0f, compliance);
    for (auto& c : m_shearConstraints)
    {
        c.compliance = m_config.shearCompliance;
    }
}

void ClothSimulator::setBendCompliance(float compliance)
{
    m_config.bendCompliance = std::max(0.0f, compliance);
    for (auto& c : m_bendConstraints)
    {
        c.compliance = m_config.bendCompliance;
    }
}

uint32_t ClothSimulator::getPinnedCount() const
{
    return static_cast<uint32_t>(m_pinConstraints.size());
}

uint32_t ClothSimulator::getConstraintCount() const
{
    return static_cast<uint32_t>(m_stretchConstraints.size()
                                  + m_shearConstraints.size()
                                  + m_bendConstraints.size()
                                  + m_dihedralConstraints.size());
}

uint32_t ClothSimulator::getDihedralConstraintCount() const
{
    return static_cast<uint32_t>(m_dihedralConstraints.size());
}

// --- Dihedral bending ---

void ClothSimulator::setDihedralBendCompliance(float compliance)
{
    m_dihedralCompliance = std::max(0.0f, compliance);
    for (auto& c : m_dihedralConstraints)
    {
        c.compliance = m_dihedralCompliance;
    }
}

float ClothSimulator::getDihedralBendCompliance() const
{
    return m_dihedralCompliance;
}

// --- Adaptive damping ---

void ClothSimulator::setSolverIterations(int iterations)
{
    // mode == None: floor 1 (today's default). mode != None: floor S+1 so at
    // least one accelerated iteration runs (Cl9 invariant
    // S < solverIterations). See cloth_solver_backend.h.
    const int floorIters = (m_convergenceMode == ClothConvergenceMode::None)
                               ? 1
                               : (CLOTH_CHEBYSHEV_DELAY + 1);
    m_solverIterations = std::clamp(iterations, floorIters, MAX_SOLVER_ITERS);
}

int ClothSimulator::getSolverIterations() const
{
    return m_solverIterations;
}

void ClothSimulator::setConvergenceMode(ClothConvergenceMode mode)
{
    m_convergenceMode = mode;
    // Switching the accelerator on requires solverIterations > S; bump the
    // default 1 up to S+1 so the accelerator actually engages.
    if (mode != ClothConvergenceMode::None
        && m_solverIterations < CLOTH_CHEBYSHEV_DELAY + 1)
    {
        m_solverIterations = CLOTH_CHEBYSHEV_DELAY + 1;
    }
}

ClothConvergenceMode ClothSimulator::getConvergenceMode() const
{
    return m_convergenceMode;
}

void ClothSimulator::setAdaptiveDamping(float factor)
{
    m_adaptiveDampingFactor = std::max(0.0f, factor);
}

float ClothSimulator::getAdaptiveDamping() const
{
    return m_adaptiveDampingFactor;
}

// --- Friction ---

void ClothSimulator::setFriction(float staticCoeff, float kineticCoeff)
{
    m_staticFriction = std::max(0.0f, staticCoeff);
    m_kineticFriction = std::max(0.0f, kineticCoeff);
}

float ClothSimulator::getStaticFriction() const
{
    return m_staticFriction;
}

float ClothSimulator::getKineticFriction() const
{
    return m_kineticFriction;
}

// --- Thick particle model ---

void ClothSimulator::setParticleRadius(float radius)
{
    m_particleRadius = std::max(0.0f, radius);
}

float ClothSimulator::getParticleRadius() const
{
    return m_particleRadius;
}

// --- Solver internals ---

void ClothSimulator::solveDistanceConstraint(DistanceConstraint& c,
                                              float compliance, float dtSub)
{
    glm::vec3& p0 = m_positions[c.i0];
    glm::vec3& p1 = m_positions[c.i1];
    float w0 = m_inverseMasses[c.i0];
    float w1 = m_inverseMasses[c.i1];

    float wSum = w0 + w1;
    if (wSum <= 0.0f)
    {
        return;  // Both pinned
    }

    glm::vec3 diff = p0 - p1;
    float dist = glm::length(diff);
    if (dist < 1e-7f)
    {
        return;  // Degenerate — particles coincident
    }

    // XPBD: C = dist - restLength
    float constraint = dist - c.restLength;
    glm::vec3 gradient = diff / dist;

    // XPBD with Rayleigh damping (Macklin et al. 2016, Section 3.5)
    // α̃ = compliance / dt²
    float dtSub2 = dtSub * dtSub;
    float alphaTilde = compliance / dtSub2;

    // β̃ = damping_coeff * dt²  (Rayleigh damping parameter)
    // γ = α̃ * β̃ / dt  — velocity-dependent damping integrated into the constraint
    // This damps oscillations along each constraint direction, providing physically
    // motivated energy dissipation that helps cloth settle to rest naturally.
    static constexpr float RAYLEIGH_DAMPING = 3.0e-7f;
    float betaTilde = RAYLEIGH_DAMPING * dtSub2;
    float gamma = alphaTilde * betaTilde / dtSub;

    // Velocity along constraint direction (for damping term)
    glm::vec3 v0 = p0 - m_prevPositions[c.i0];
    glm::vec3 v1 = p1 - m_prevPositions[c.i1];
    float dCdt = glm::dot(gradient, v0 - v1);  // Rate of constraint change

    // XPBD correction with Rayleigh damping:
    // Δλ = -(C + α̃ * λ + γ * dC/dt) / (w0 + w1 + α̃ + γ)
    // We use λ = 0 per-substep (reset each substep in XPBD small-steps approach)
    float denom = wSum + alphaTilde + gamma;
    float deltaLambda = -(constraint + gamma * dCdt) / denom;

    p0 += gradient * (w0 * deltaLambda);
    p1 -= gradient * (w1 * deltaLambda);
}

void ClothSimulator::solvePinConstraints()
{
    for (const auto& pin : m_pinConstraints)
    {
        m_positions[pin.index] = pin.position;
    }
}

void ClothSimulator::applyCollisions()
{
    // Collision margin: particles are pushed to surface + margin rather than
    // exactly to the surface. This prevents tunneling when discrete time steps
    // cause a particle to barely touch the surface — without margin, the next
    // frame's constraint solving can push it back through.
    static constexpr float BASE_COLLISION_MARGIN = 0.015f;  // 1.5cm
    // Thick particle model: add particle radius to collision margin
    float COLLISION_MARGIN = BASE_COLLISION_MARGIN + m_particleRadius;

    uint32_t count = static_cast<uint32_t>(m_positions.size());

    // Coulomb friction at a contact, as a position correction (3D_E-0875).
    // It must act on positions: step 7 of simulate() rebuilds velocity from
    // (position - prevPosition), so a velocity edit here would be lost.
    // `depth` is how far the contact just pushed the particle out, which is
    // the normal impulse times dt^2/m that Coulomb friction is proportional to.
    // The tangential move this substep is cancelled while it is under
    // staticFriction x depth (stick), else shortened by kineticFriction x depth.
    // Mirrored in cloth_collision.comp.glsl's applyFriction.
    auto applyFriction = [this](uint32_t i, const glm::vec3& normal, float depth)
    {
        if (depth <= 0.0f || (m_staticFriction <= 0.0f && m_kineticFriction <= 0.0f))
        {
            return;
        }
        glm::vec3 moved = m_positions[i] - m_prevPositions[i];
        glm::vec3 tangent = moved - normal * glm::dot(moved, normal);
        float tangentLen = glm::length(tangent);
        if (tangentLen < 1e-9f)
        {
            return;
        }
        if (tangentLen < m_staticFriction * depth)
        {
            m_positions[i] -= tangent;  // Static friction: stick.
        }
        else
        {
            m_positions[i] -= tangent * std::min(1.0f, m_kineticFriction * depth / tangentLen);
        }
    };

    // Ground plane collision
    float groundWithMargin = m_groundPlaneY + COLLISION_MARGIN;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (m_inverseMasses[i] <= 0.0f)
        {
            continue;
        }
        if (m_positions[i].y < groundWithMargin)
        {
            const float depth = groundWithMargin - m_positions[i].y;
            m_positions[i].y = groundWithMargin;
            glm::vec3 groundNormal(0.0f, 1.0f, 0.0f);
            if (m_velocities[i].y < 0.0f)
            {
                m_velocities[i].y = 0.0f;
            }
            applyFriction(i, groundNormal, depth);
        }
    }

    // Sphere collisions
    for (const auto& sphere : m_sphereColliders)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }

            glm::vec3 toParticle = m_positions[i] - sphere.center;
            float dist = glm::length(toParticle);
            float effectiveR = sphere.radius + COLLISION_MARGIN;
            if (dist < effectiveR && dist > 1e-7f)
            {
                // Push particle to surface + margin
                glm::vec3 normal = toParticle / dist;
                m_positions[i] = sphere.center + normal * effectiveR;

                // Remove inward velocity component
                float velDotN = glm::dot(m_velocities[i], normal);
                if (velDotN < 0.0f)
                {
                    m_velocities[i] -= normal * velDotN;
                }
                applyFriction(i, normal, effectiveR - dist);
            }
        }
    }

    // Box collisions (axis-aligned) — push out along shortest penetration axis
    // Expand box by margin so particles are kept slightly outside the geometry
    for (const auto& box : m_boxColliders)
    {
        glm::vec3 bMin = box.min - glm::vec3(COLLISION_MARGIN);
        glm::vec3 bMax = box.max + glm::vec3(COLLISION_MARGIN);

        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }

            const glm::vec3& pos = m_positions[i];

            // Check if particle is inside the expanded box
            if (pos.x < bMin.x || pos.x > bMax.x ||
                pos.y < bMin.y || pos.y > bMax.y ||
                pos.z < bMin.z || pos.z > bMax.z)
            {
                continue;  // Outside — no collision
            }

            // Find the axis with smallest penetration depth and push out
            float dx_min = pos.x - bMin.x;
            float dx_max = bMax.x - pos.x;
            float dy_min = pos.y - bMin.y;
            float dy_max = bMax.y - pos.y;
            float dz_min = pos.z - bMin.z;
            float dz_max = bMax.z - pos.z;

            float minPen = dx_min;
            glm::vec3 pushDir(-1, 0, 0);

            if (dx_max < minPen) { minPen = dx_max; pushDir = glm::vec3(1, 0, 0); }
            if (dy_min < minPen) { minPen = dy_min; pushDir = glm::vec3(0, -1, 0); }
            if (dy_max < minPen) { minPen = dy_max; pushDir = glm::vec3(0, 1, 0); }
            if (dz_min < minPen) { minPen = dz_min; pushDir = glm::vec3(0, 0, -1); }
            if (dz_max < minPen) { minPen = dz_max; pushDir = glm::vec3(0, 0, 1); }

            m_positions[i] += pushDir * minPen;

            // Remove velocity component going into the box
            float velDotN = glm::dot(m_velocities[i], -pushDir);
            if (velDotN > 0.0f)
            {
                m_velocities[i] += pushDir * velDotN;
            }
            applyFriction(i, pushDir, minPen);
        }
    }

    // Cylinder collisions (Y-axis aligned) — 2D distance check in XZ plane
    for (const auto& cyl : m_cylinderColliders)
    {
        float cylTop = cyl.base.y + cyl.height;
        float effectiveR = cyl.radius + COLLISION_MARGIN;

        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }

            // Skip if particle is above or below the cylinder
            if (m_positions[i].y < cyl.base.y || m_positions[i].y > cylTop)
            {
                continue;
            }

            // 2D distance in XZ plane from cylinder axis
            float dx = m_positions[i].x - cyl.base.x;
            float dz = m_positions[i].z - cyl.base.z;
            float dist2D = std::sqrt(dx * dx + dz * dz);

            if (dist2D < effectiveR && dist2D > 1e-7f)
            {
                // Push particle to cylinder surface + margin
                glm::vec3 normal2D(dx / dist2D, 0.0f, dz / dist2D);
                m_positions[i] = glm::vec3(cyl.base.x, m_positions[i].y, cyl.base.z)
                                 + normal2D * effectiveR;

                // Remove inward velocity component
                float velDotN = glm::dot(m_velocities[i], normal2D);
                if (velDotN < 0.0f)
                {
                    m_velocities[i] -= normal2D * velDotN;
                }
                applyFriction(i, normal2D, effectiveR - dist2D);
            }
        }
    }

    // Plane collisions — push particles to positive-normal side.
    // No margin for planes: they are abstract boundaries (bow-limiters, ceilings),
    // not physical geometry. Adding margin to planes injects energy that accumulates
    // through constraint interaction and causes panels to drift.
    for (const auto& plane : m_planeColliders)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }

            float dist = glm::dot(m_positions[i], plane.normal) - plane.offset;
            if (dist < 0.0f)
            {
                m_positions[i] -= plane.normal * dist;

                // Remove velocity component going into the plane
                float velDotN = glm::dot(m_velocities[i], plane.normal);
                if (velDotN < 0.0f)
                {
                    m_velocities[i] -= plane.normal * velDotN;
                }
                applyFriction(i, plane.normal, -dist);
            }
        }
    }

    // Triangle mesh collisions (BVH-accelerated)
    for (const auto* mesh : m_meshColliders)
    {
        if (mesh == nullptr || !mesh->isBuilt())
        {
            continue;
        }

        for (uint32_t i = 0; i < count; ++i)
        {
            if (m_inverseMasses[i] <= 0.0f)
            {
                continue;
            }

            glm::vec3 closestPt;
            glm::vec3 normal;
            float dist = 0.0f;

            if (mesh->queryClosest(m_positions[i], COLLISION_MARGIN, closestPt, normal, dist))
            {
                // Push particle to surface + margin along normal
                m_positions[i] = closestPt + normal * COLLISION_MARGIN;

                // Remove inward velocity component
                float velDotN = glm::dot(m_velocities[i], normal);
                if (velDotN < 0.0f)
                {
                    m_velocities[i] -= normal * velDotN;
                }
                applyFriction(i, normal, COLLISION_MARGIN - dist);
            }
        }
    }

    // Self-collision (spatial hash broad phase + distance narrow phase)
    applySelfCollision();
}

// ---------------------------------------------------------------------------
// Mesh collider management
// ---------------------------------------------------------------------------

void ClothSimulator::addMeshCollider(ClothMeshCollider* collider)
{
    if (collider != nullptr)
    {
        if (m_meshColliders.size() >= static_cast<size_t>(MAX_MESH_COLLIDERS))
        {
            Logger::warning("[ClothSimulator] mesh collider cap reached; dropping this one");
            return;
        }
        m_meshColliders.push_back(collider);
    }
}

void ClothSimulator::clearMeshColliders()
{
    m_meshColliders.clear();
}

// ---------------------------------------------------------------------------
// Self-collision
// ---------------------------------------------------------------------------

void ClothSimulator::enableSelfCollision(bool enable)
{
    m_selfCollision = enable;
}

void ClothSimulator::setSelfCollisionDistance(float distance)
{
    m_selfCollisionDist = std::max(distance, 0.001f);
}

bool ClothSimulator::isSelfCollisionEnabled() const
{
    return m_selfCollision;
}

float ClothSimulator::getSelfCollisionDistance() const
{
    return m_selfCollisionDist;
}

void ClothSimulator::rebuildSelfCollisionHashIfEnabled()
{
    // Phase 10.9 Pe9: hoisted out of `applySelfCollision()` so the substep
    // can rebuild once and let both `applyCollisions()` passes share the
    // result. The cell size = 2× collision distance is wider than any
    // realistic single-substep particle motion, so the hash stays valid
    // as a broad-phase candidate set across the two passes.
    if (!m_selfCollision || m_positions.size() < 4) return;
    m_spatialHash.build(m_positions.data(),
                        static_cast<uint32_t>(m_positions.size()),
                        m_selfCollisionDist * 2.0f);
}

void ClothSimulator::applySelfCollision()
{
    if (!m_selfCollision || m_positions.size() < 4)
    {
        return;
    }

    uint32_t count = static_cast<uint32_t>(m_positions.size());

    // Spatial hash is built once per substep by
    // `rebuildSelfCollisionHashIfEnabled()` (called from the substep
    // loop). No rebuild here — narrow-phase distance check below uses
    // live positions, so a one-substep-old broad-phase hash is fine.

    for (uint32_t i = 0; i < count; ++i)
    {
        if (m_inverseMasses[i] <= 0.0f)
        {
            continue;
        }

        m_selfCollisionNeighbors.clear();
        m_spatialHash.query(m_positions[i], m_selfCollisionDist, i,
                            m_selfCollisionNeighbors);

        for (uint32_t j : m_selfCollisionNeighbors)
        {
            // Avoid duplicate pairs (only process i < j)
            if (j <= i)
            {
                continue;
            }
            if (m_inverseMasses[j] <= 0.0f)
            {
                continue;
            }
            // Skip adjacent grid neighbors (they share mesh edges/triangles)
            if (areGridAdjacent(i, j))
            {
                continue;
            }

            glm::vec3 diff = m_positions[j] - m_positions[i];
            float dist = glm::length(diff);

            if (dist < m_selfCollisionDist && dist > 1e-7f)
            {
                // Push particles apart symmetrically
                glm::vec3 normal = diff / dist;
                float correction = (m_selfCollisionDist - dist) * 0.5f;
                m_positions[i] -= normal * correction;
                m_positions[j] += normal * correction;

                // Dampen relative velocity along collision normal
                glm::vec3 relVel = m_velocities[j] - m_velocities[i];
                float relVelN = glm::dot(relVel, normal);
                if (relVelN < 0.0f)
                {
                    m_velocities[i] += normal * (relVelN * 0.5f);
                    m_velocities[j] -= normal * (relVelN * 0.5f);
                }
            }
        }
    }
}

bool ClothSimulator::areGridAdjacent(uint32_t i, uint32_t j) const
{
    if (m_gridW == 0)
    {
        return false;
    }

    uint32_t ri = i / m_gridW;
    uint32_t ci = i % m_gridW;
    uint32_t rj = j / m_gridW;
    uint32_t cj = j % m_gridW;

    int dr = static_cast<int>(ri) - static_cast<int>(rj);
    int dc = static_cast<int>(ci) - static_cast<int>(cj);

    return (dr >= -1 && dr <= 1 && dc >= -1 && dc <= 1);
}

// ---------------------------------------------------------------------------
// Dihedral bending constraints
// ---------------------------------------------------------------------------

void ClothSimulator::buildDihedralConstraints()
{
    m_dihedralConstraints.clear();

    if (m_indices.size() < 6)
    {
        return;  // Need at least 2 triangles
    }

    // Phase 10.9 Cl6: sort-based edge adjacency. The previous
    // unordered_map<uint64_t, EdgeInfo> path paid a hash + bucket-chain +
    // potential rehash on every insert (390k inserts on a 256² cloth, a
    // measurable hitch in the editor's "apply preset" path). Pushing one
    // EdgeRef per directed edge into a contiguous vector + std::sort is
    // cache-friendly and amortises better. Mirrors the same refactor in
    // the shared `generateDihedralConstraints` (cloth_constraint_graph.cpp)
    // so both backends benefit.
    struct EdgeRef
    {
        uint64_t key;
        uint32_t wing;
    };
    std::vector<EdgeRef> edges;
    edges.reserve(m_indices.size());

    auto packEdge = [](uint32_t a, uint32_t b) -> uint64_t
    {
        if (a > b) std::swap(a, b);
        return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
    };

    for (size_t t = 0; t + 2 < m_indices.size(); t += 3)
    {
        uint32_t tri[3] = { m_indices[t], m_indices[t + 1], m_indices[t + 2] };

        for (int e = 0; e < 3; ++e)
        {
            uint32_t e0 = tri[e];
            uint32_t e1 = tri[(e + 1) % 3];
            uint32_t wing = tri[(e + 2) % 3];  // Vertex opposite this edge
            edges.push_back({ packEdge(e0, e1), wing });
        }
    }

    std::sort(edges.begin(), edges.end(),
              [](const EdgeRef& a, const EdgeRef& b) { return a.key < b.key; });

    // Walk runs of equal keys. Manifold interior edge → exactly 2 incident
    // triangles → emit one constraint. Boundary (run length 1) and
    // non-manifold (run length > 2) edges are silently skipped, matching
    // the previous behaviour.
    for (size_t i = 0; i < edges.size();)
    {
        size_t j = i + 1;
        while (j < edges.size() && edges[j].key == edges[i].key) ++j;

        if (j - i == 2)
        {
            const uint64_t key   = edges[i].key;
            const uint32_t wing0 = edges[i].wing;
            const uint32_t wing1 = edges[i + 1].wing;
            const uint32_t edgeV0 = static_cast<uint32_t>(key >> 32);
            const uint32_t edgeV1 = static_cast<uint32_t>(key & 0xFFFFFFFFu);

            // p0 = wing of triangle 0, p1 = wing of triangle 1
            // p2 = edge start, p3 = edge end
            const glm::vec3& p0 = m_positions[wing0];
            const glm::vec3& p1 = m_positions[wing1];
            const glm::vec3& p2 = m_positions[edgeV0];
            const glm::vec3& p3 = m_positions[edgeV1];

            // Compute rest angle
            glm::vec3 n1 = glm::cross(p2 - p0, p3 - p0);
            glm::vec3 n2 = glm::cross(p3 - p1, p2 - p1);
            float len1 = glm::length(n1);
            float len2 = glm::length(n2);

            float restAngle = 0.0f;  // Default flat
            if (len1 > 1e-7f && len2 > 1e-7f)
            {
                n1 /= len1;
                n2 /= len2;
                float cosAngle = glm::clamp(glm::dot(n1, n2), -1.0f, 1.0f);
                restAngle = fastAcos(cosAngle);
            }

            m_dihedralConstraints.push_back({
                wing0, wing1, edgeV0, edgeV1,
                restAngle, m_dihedralCompliance
            });
        }

        i = j;
    }
}

void ClothSimulator::solveDihedralConstraint(DihedralConstraint& c, float dtSub)
{
    glm::vec3& p0 = m_positions[c.p0];  // Wing vertex 0
    glm::vec3& p1 = m_positions[c.p1];  // Wing vertex 1
    glm::vec3& p2 = m_positions[c.p2];  // Shared edge start
    glm::vec3& p3 = m_positions[c.p3];  // Shared edge end

    float w0 = m_inverseMasses[c.p0];
    float w1 = m_inverseMasses[c.p1];
    float w2 = m_inverseMasses[c.p2];
    float w3 = m_inverseMasses[c.p3];

    float wTotal = w0 + w1 + w2 + w3;
    if (wTotal <= 0.0f)
    {
        return;  // All pinned
    }

    // Compute triangle normals
    glm::vec3 n1 = glm::cross(p2 - p0, p3 - p0);
    glm::vec3 n2 = glm::cross(p3 - p1, p2 - p1);
    float len1 = glm::length(n1);
    float len2 = glm::length(n2);

    if (len1 < 1e-7f || len2 < 1e-7f)
    {
        return;  // Degenerate triangle
    }

    n1 /= len1;
    n2 /= len2;

    // Current dihedral angle
    float cosAngle = glm::clamp(glm::dot(n1, n2), -1.0f, 1.0f);
    float phi = fastAcos(cosAngle);

    // Constraint value
    float constraint = phi - c.restAngle;
    if (std::abs(constraint) < 1e-7f)
    {
        return;  // Already at rest angle
    }

    // Shared edge vector
    glm::vec3 e = p3 - p2;
    float elen = glm::length(e);
    if (elen < 1e-7f)
    {
        return;  // Degenerate edge
    }
    float invElen = 1.0f / elen;

    // Gradients (Müller et al. 2007)
    glm::vec3 grad0 = n1 * elen;
    glm::vec3 grad1 = n2 * elen;
    glm::vec3 grad2 = n1 * (glm::dot(p0 - p3, e) * invElen)
                     + n2 * (glm::dot(p1 - p3, e) * invElen);
    glm::vec3 grad3 = n1 * (glm::dot(p2 - p0, e) * invElen)
                     + n2 * (glm::dot(p2 - p1, e) * invElen);

    // XPBD correction
    float dtSub2 = dtSub * dtSub;
    float alphaTilde = c.compliance / dtSub2;

    float wSum = w0 * glm::dot(grad0, grad0)
               + w1 * glm::dot(grad1, grad1)
               + w2 * glm::dot(grad2, grad2)
               + w3 * glm::dot(grad3, grad3);

    if (wSum + alphaTilde < 1e-10f)
    {
        return;
    }

    float lambda = -constraint / (wSum + alphaTilde);

    // Sign correction: if cross(n1, n2) points along the edge, angle is positive
    if (glm::dot(glm::cross(n1, n2), e) > 0.0f)
    {
        lambda = -lambda;
    }

    p0 += grad0 * (w0 * lambda);
    p1 += grad1 * (w1 * lambda);
    p2 += grad2 * (w2 * lambda);
    p3 += grad3 * (w3 * lambda);
}

// ---------------------------------------------------------------------------
// Constraint ordering (BFS from pins)
// ---------------------------------------------------------------------------

void ClothSimulator::sortConstraintsByDepth()
{
    uint32_t count = static_cast<uint32_t>(m_positions.size());
    m_particleDepth.assign(count, UINT32_MAX);

    // BFS from all pinned particles
    std::vector<uint32_t> queue;
    queue.reserve(count);
    for (const auto& pin : m_pinConstraints)
    {
        m_particleDepth[pin.index] = 0;
        queue.push_back(pin.index);
    }

    // Build adjacency from stretch constraints (direct neighbors)
    std::vector<std::vector<uint32_t>> adj(count);
    for (const auto& c : m_stretchConstraints)
    {
        adj[c.i0].push_back(c.i1);
        adj[c.i1].push_back(c.i0);
    }

    // BFS
    size_t front = 0;
    while (front < queue.size())
    {
        uint32_t cur = queue[front++];
        uint32_t depth = m_particleDepth[cur];
        for (uint32_t neighbor : adj[cur])
        {
            if (m_particleDepth[neighbor] == UINT32_MAX)
            {
                m_particleDepth[neighbor] = depth + 1;
                queue.push_back(neighbor);
            }
        }
    }

    // Sort each constraint list by minimum depth of participating particles
    auto depthOf = [this](const DistanceConstraint& c) -> uint32_t
    {
        return std::min(m_particleDepth[c.i0], m_particleDepth[c.i1]);
    };

    std::sort(m_stretchConstraints.begin(), m_stretchConstraints.end(),
        [&](const DistanceConstraint& a, const DistanceConstraint& b)
        { return depthOf(a) < depthOf(b); });

    std::sort(m_shearConstraints.begin(), m_shearConstraints.end(),
        [&](const DistanceConstraint& a, const DistanceConstraint& b)
        { return depthOf(a) < depthOf(b); });

    std::sort(m_bendConstraints.begin(), m_bendConstraints.end(),
        [&](const DistanceConstraint& a, const DistanceConstraint& b)
        { return depthOf(a) < depthOf(b); });

    auto dihedralDepth = [this](const DihedralConstraint& c) -> uint32_t
    {
        return std::min({m_particleDepth[c.p0], m_particleDepth[c.p1],
                         m_particleDepth[c.p2], m_particleDepth[c.p3]});
    };

    std::sort(m_dihedralConstraints.begin(), m_dihedralConstraints.end(),
        [&](const DihedralConstraint& a, const DihedralConstraint& b)
        { return dihedralDepth(a) < dihedralDepth(b); });

    m_constraintsSorted = true;
}

void ClothSimulator::recomputeNormals()
{
    uint32_t count = static_cast<uint32_t>(m_normals.size());

    // Zero all normals
    for (uint32_t i = 0; i < count; ++i)
    {
        m_normals[i] = glm::vec3(0.0f);
    }

    // Accumulate face normals (area-weighted by cross product magnitude)
    for (size_t t = 0; t + 2 < m_indices.size(); t += 3)
    {
        uint32_t i0 = m_indices[t];
        uint32_t i1 = m_indices[t + 1];
        uint32_t i2 = m_indices[t + 2];

        glm::vec3 edge1 = m_positions[i1] - m_positions[i0];
        glm::vec3 edge2 = m_positions[i2] - m_positions[i0];
        glm::vec3 faceNormal = glm::cross(edge1, edge2);

        m_normals[i0] += faceNormal;
        m_normals[i1] += faceNormal;
        m_normals[i2] += faceNormal;
    }

    // Normalize using fast inverse sqrt (avoids per-particle sqrt)
    for (uint32_t i = 0; i < count; ++i)
    {
        float len2 = glm::dot(m_normals[i], m_normals[i]);
        if (len2 > 1e-14f)
        {
            m_normals[i] *= fastInvSqrt(len2);
        }
        else
        {
            m_normals[i] = glm::vec3(0.0f, 1.0f, 0.0f);
        }
    }
}

void ClothSimulator::applyWind(float dt)
{
    if (!m_windModel.precomputed() || dt <= 0.0f)
    {
        return;
    }

    const glm::vec3 baseWindVel = m_windModel.baseWindVelocity();
    const bool full = (m_windModel.windQuality() == WindQuality::FULL);
    const float drag = m_windModel.dragCoefficient();

    // --- Apply cached per-particle perturbation (FULL quality only) ---
    if (full)
    {
        const std::vector<glm::vec3>& particleWind = m_windModel.particleWind();
        if (!particleWind.empty())
        {
            uint32_t count = m_gridW * m_gridH;
            for (uint32_t i = 0; i < count; ++i)
            {
                m_velocities[i] += particleWind[i] * dt;
            }
        }
    }

    // --- Per-triangle aerodynamic drag (FULL + APPROXIMATE) ---
    const std::vector<float>& triTurb = m_windModel.triangleTurbulence();
    float dtOver3 = dt / 3.0f;
    size_t triCount = m_indices.size() / 3;
    for (size_t ti = 0; ti < triCount; ++ti)
    {
        uint32_t i0 = m_indices[ti * 3];
        uint32_t i1 = m_indices[ti * 3 + 1];
        uint32_t i2 = m_indices[ti * 3 + 2];

        // Use cached turbulence factor (FULL) or uniform wind (APPROXIMATE)
        glm::vec3 windVel = full ? (baseWindVel * triTurb[ti]) : baseWindVel;

        glm::vec3 vAvg = (m_velocities[i0] + m_velocities[i1] + m_velocities[i2]) / 3.0f;
        glm::vec3 vRel = windVel - vAvg;

        glm::vec3 edge1 = m_positions[i1] - m_positions[i0];
        glm::vec3 edge2 = m_positions[i2] - m_positions[i0];
        glm::vec3 crossProd = glm::cross(edge1, edge2);
        float area2 = glm::length(crossProd);

        if (area2 < 1e-7f)
        {
            continue;
        }

        glm::vec3 normal = crossProd / area2;
        float area = area2 * 0.5f;

        float vDotN = glm::dot(vRel, normal);
        glm::vec3 force = normal * (0.5f * drag * area * vDotN);
        glm::vec3 perVertex = force * dtOver3;

        if (m_inverseMasses[i0] > 0.0f) m_velocities[i0] += perVertex * m_inverseMasses[i0];
        if (m_inverseMasses[i1] > 0.0f) m_velocities[i1] += perVertex * m_inverseMasses[i1];
        if (m_inverseMasses[i2] > 0.0f) m_velocities[i2] += perVertex * m_inverseMasses[i2];
    }
}

} // namespace Vestige
