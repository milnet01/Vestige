// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cloth_component.cpp
/// @brief ClothComponent implementation — thin wrapper around an
///        `IClothSolverBackend` (CPU XPBD or GPU compute).

#include "physics/cloth_component.h"
#include "physics/cloth_simulator.h"  // For ClothConfig definition.
#include "physics/gpu_cloth_simulator.h"
#include "profiler/cpu_profiler.h"
#include "core/logger.h"

namespace Vestige
{

std::string ClothComponent::s_defaultShaderPath;

void ClothComponent::setDefaultShaderPath(const std::string& path)
{
    s_defaultShaderPath = path;
}

void ClothComponent::initialize(const ClothConfig& config, std::shared_ptr<Material> material,
                                uint32_t seed)
{
    m_material = std::move(material);
    m_ready = false;

    // Backend selection — factory consults particle-count threshold +
    // GpuClothSimulator::isSupported() to pick CPU vs GPU. Callers override
    // via setBackendPolicy() before initialize().
    const std::string& shaderPath = m_shaderPath.empty() ? s_defaultShaderPath : m_shaderPath;
    m_simulator = createClothSolverBackend(config, m_backendPolicy, shaderPath);
    m_simulator->initialize(config, seed);
    const auto* gpu = dynamic_cast<const GpuClothSimulator*>(m_simulator.get());
    if (gpu && gpu->isInitialized() && !gpu->hasShaders())
    {
        // A GPU solver with no compute shaders never moves the cloth.
        Logger::warning("ClothComponent: GPU cloth shaders did not load from '" + shaderPath +
                        "'; using the CPU solver");
        m_simulator = createClothSolverBackend(config, ClothBackendPolicy::FORCE_CPU, "");
        m_simulator->initialize(config, seed);
    }
    if (!m_simulator->isInitialized())
    {
        // A refused config (grid under 2x2, a bad mass) leaves nothing to
        // draw: stay not-ready instead of building an empty mesh.
        Logger::warning("ClothComponent: the cloth config was refused; the cloth is not created");
        return;
    }

    uint32_t count = m_simulator->getParticleCount();
    const glm::vec3* positions = m_simulator->getPositions();
    const glm::vec3* normals   = m_simulator->getNormals();
    const auto& texCoords      = m_simulator->getTexCoords();
    const auto& indices        = m_simulator->getIndices();

    // Build initial vertex buffer.
    m_vertexBuffer.resize(count);
    glm::vec3 white(1.0f);
    for (uint32_t i = 0; i < count; ++i)
    {
        m_vertexBuffer[i].position = positions[i];
        m_vertexBuffer[i].normal = normals[i];
        m_vertexBuffer[i].color = white;
        m_vertexBuffer[i].texCoord = texCoords[i];
        m_vertexBuffer[i].tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        m_vertexBuffer[i].bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
    }

    std::vector<uint32_t> indicesCopy(indices.begin(), indices.end());
    calculateTangents(m_vertexBuffer, indicesCopy);
    m_mesh.create(m_vertexBuffer, indicesCopy);

    m_ready = true;
}

void ClothComponent::update(float deltaTime)
{
    VESTIGE_PROFILE_SCOPE("ClothSim");
    if (!m_ready || !m_isEnabled || !m_simulator)
    {
        return;
    }

    m_timeAccumulator += deltaTime;

    int steps = 0;
    while (m_timeAccumulator >= FIXED_DT && steps < MAX_STEPS_PER_FRAME)
    {
        m_simulator->simulate(FIXED_DT);
        m_timeAccumulator -= FIXED_DT;
        ++steps;
    }

    if (m_timeAccumulator > FIXED_DT * static_cast<float>(MAX_STEPS_PER_FRAME))
    {
        m_timeAccumulator = 0.0f;
    }

    if (steps == 0) return;

    uint32_t count = m_simulator->getParticleCount();
    const glm::vec3* positions = m_simulator->getPositions();
    const glm::vec3* normals   = m_simulator->getNormals();

    for (uint32_t i = 0; i < count; ++i)
    {
        m_vertexBuffer[i].position = positions[i];
        m_vertexBuffer[i].normal = normals[i];
    }

    if (m_material && m_material->hasNormalMap())
    {
        calculateTangents(m_vertexBuffer, m_simulator->getIndices());
    }

    m_mesh.updateVertices(m_vertexBuffer);
}

void ClothComponent::syncMesh()
{
    if (!m_ready || !m_simulator) return;

    // Phase 10.9 Cl2: refresh renderer-facing buffers from the current
    // particle positions without integrating physics. The previous
    // `simulate(0.0001f)` call silently ticked gravity and wind on
    // every mesh refresh — wrong for pin-drag and scene-load reset
    // paths where the user expects a pure passthrough.
    m_simulator->syncBuffersOnly();

    uint32_t count = m_simulator->getParticleCount();
    const glm::vec3* positions = m_simulator->getPositions();
    const glm::vec3* normals   = m_simulator->getNormals();

    for (uint32_t i = 0; i < count; ++i)
    {
        m_vertexBuffer[i].position = positions[i];
        m_vertexBuffer[i].normal = normals[i];
    }

    calculateTangents(m_vertexBuffer, m_simulator->getIndices());
    m_mesh.updateVertices(m_vertexBuffer);
}

void ClothComponent::reset()
{
    if (!m_ready || !m_simulator) return;
    m_simulator->reset();
    syncMesh();
}

void ClothComponent::applyPreset(ClothPresetType type)
{
    if (!m_ready || !m_simulator) return;

    if (type == ClothPresetType::CUSTOM)
    {
        m_presetType = ClothPresetType::CUSTOM;
        return;
    }

    ClothPresetConfig preset = ClothPresets::getPresetConfig(type);

    m_simulator->setParticleMass(preset.solver.particleMass);
    m_simulator->setSubsteps(preset.solver.substeps);
    m_simulator->setDamping(preset.solver.damping);
    m_simulator->setStretchCompliance(preset.solver.stretchCompliance);
    m_simulator->setShearCompliance(preset.solver.shearCompliance);
    m_simulator->setBendCompliance(preset.solver.bendCompliance);

    // Not from the wind velocity: at zero strength that has no direction.
    glm::vec3 windDir = m_simulator->getWindDirection();
    if (windDir == glm::vec3(0.0f))
    {
        windDir = glm::vec3(0.0f, 0.0f, 1.0f);
    }
    m_simulator->setWind(windDir, preset.windStrength);
    m_simulator->setDragCoefficient(preset.dragCoefficient);
    m_simulator->setFriction(preset.staticFriction, preset.kineticFriction);

    m_presetType = type;
}

IClothSolverBackend& ClothComponent::getSimulator()
{
    return *m_simulator;
}

const IClothSolverBackend& ClothComponent::getSimulator() const
{
    return *m_simulator;
}

DynamicMesh& ClothComponent::getMesh()             { return m_mesh; }
const DynamicMesh& ClothComponent::getMesh() const { return m_mesh; }
const std::shared_ptr<Material>& ClothComponent::getMaterial() const { return m_material; }
bool ClothComponent::isReady() const { return m_ready; }

std::unique_ptr<Component> ClothComponent::clone() const
{
    auto copy = std::make_unique<ClothComponent>();
    copy->m_backendPolicy = m_backendPolicy;
    copy->m_shaderPath    = m_shaderPath;
    copy->m_material      = m_material;
    copy->m_presetType    = m_presetType;
    copy->setEnabled(m_isEnabled);
    return copy;
}

} // namespace Vestige
