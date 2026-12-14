// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cloth_component.h
/// @brief Entity component that owns a ClothSimulator and DynamicMesh for rendering.
#pragma once

#include "physics/cloth_backend_factory.h"
#include "physics/cloth_presets.h"
#include "physics/cloth_simulator.h"
#include "physics/cloth_solver_backend.h"
#include "renderer/dynamic_mesh.h"
#include "renderer/material.h"
#include "scene/component.h"

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Component that integrates cloth simulation with the rendering pipeline.
///
/// Owns a cloth solver backend (CPU XPBD or GPU compute) and a DynamicMesh (GPU-streamable).
/// Each frame, update() runs the simulation, copies particle positions and normals
/// into the vertex buffer, and uploads to the GPU.
class ClothComponent : public Component
{
public:
    /// @brief Initializes the cloth with the given config and material.
    /// @param seed Unique seed for wind randomness (0 = default).
    void initialize(const ClothConfig& config, std::shared_ptr<Material> material,
                    uint32_t seed = 0);

    /// @brief Per-frame update: simulate physics, update mesh vertices.
    void update(float deltaTime) override;

    /// @brief Deep-copies configuration + policy; does not carry GPU state.
    ///
    /// Follows the same contract as WaterSurfaceComponent and
    /// GPUParticleEmitter: the clone is expected to have
    /// `initialize()` called on it (typically by the scene serialiser
    /// or by the caller of the editor duplicate action) to rebuild
    /// its solver backend + mesh. Cloning the live simulator state is
    /// not meaningful — the backend owns either a non-copyable GPU
    /// buffer (GPU path) or per-particle state that is cheap to
    /// rebuild from the `ClothConfig` (CPU path).
    std::unique_ptr<Component> clone() const override;

    /// @brief Access the underlying solver backend (CPU XPBD or GPU compute).
    ///
    /// Returns the `IClothSolverBackend` interface so callers see the same
    /// surface regardless of which backend was auto-selected at `initialize()`.
    /// The concrete backend is chosen by `ClothBackendFactory` — the GPU path
    /// engages above `GPU_AUTO_SELECT_THRESHOLD` particles when compute is
    /// available. The overloads keep the old call-site `getSimulator()` name
    /// so existing code (`inspector_panel`, `engine.cpp`) needs no rename.
    IClothSolverBackend& getSimulator();
    const IClothSolverBackend& getSimulator() const;

    /// @brief Selects the backend policy used at the **next** `initialize()`.
    ///
    /// Defaults to `AUTO`. Game code can pin to `FORCE_CPU` for
    /// deterministic-regression tests, or `FORCE_GPU` to exercise the GPU
    /// path on a small cloth (threshold check is bypassed). Without compute
    /// shader support `FORCE_GPU` still runs on the CPU, with a warning.
    void setBackendPolicy(ClothBackendPolicy policy) { m_backendPolicy = policy; }

    /// @brief Returns the policy currently in effect for the next initialize().
    ClothBackendPolicy getBackendPolicy() const { return m_backendPolicy; }

    /// @brief Shader directory for the GPU backend, overriding the default
    /// below for this component. Empty (the default) uses the default.
    void setShaderPath(const std::string& path) { m_shaderPath = path; }

    /// @brief Sets the shader directory every component without its own
    /// path hands the GPU backend. Engine::initialize sets it to the asset
    /// root's shaders folder. With no directory at all, the factory falls
    /// back to the CPU with a one-line warning.
    static void setDefaultShaderPath(const std::string& path);

    /// @brief Access the dynamic mesh for rendering.
    DynamicMesh& getMesh();
    const DynamicMesh& getMesh() const;

    /// @brief Access the material.
    const std::shared_ptr<Material>& getMaterial() const;

    /// @brief Forces the mesh to sync with current particle positions.
    /// Call after externally modifying particle positions (e.g., pinning setup).
    void syncMesh();

    /// @brief Resets the cloth to its initial hanging position.
    void reset();

    /// @brief Returns true if initialize() has been called successfully.
    bool isReady() const;

    /// @brief Gets the current preset type (CUSTOM if manually modified).
    ClothPresetType getPresetType() const { return m_presetType; }

    /// @brief Sets the preset type tracker (does not apply parameters).
    void setPresetType(ClothPresetType type) { m_presetType = type; }

    /// @brief Applies a preset's solver and wind parameters without reinitializing the grid.
    void applyPreset(ClothPresetType type);

private:
    std::unique_ptr<IClothSolverBackend> m_simulator;  ///< CPU XPBD or GPU compute.
    ClothBackendPolicy m_backendPolicy = ClothBackendPolicy::AUTO;
    std::string m_shaderPath;            ///< Passed to GPU backend via the factory.
    static std::string s_defaultShaderPath;  ///< Used when m_shaderPath is empty.
    DynamicMesh m_mesh;
    std::shared_ptr<Material> m_material;
    std::vector<Vertex> m_vertexBuffer;  ///< CPU-side vertex data for mesh updates
    ClothPresetType m_presetType = ClothPresetType::CUSTOM;
    float m_timeAccumulator = 0.0f;      ///< Fixed timestep accumulator
    bool m_ready = false;

    static constexpr float FIXED_DT = 1.0f / 60.0f;  ///< Simulate at 60 Hz
    static constexpr int MAX_STEPS_PER_FRAME = 4;     ///< Safety cap
};

} // namespace Vestige
