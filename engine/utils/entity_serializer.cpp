// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file entity_serializer.cpp
/// @brief Entity tree serialization/deserialization implementation.
///
/// Per-component JSON read/write is dispatched through
/// `ComponentSerializerRegistry` (ROADMAP Phase 10.9 Slice 1 F3).
/// The registry is populated once via `ensureBuiltinsRegistered()`
/// on first use; callers outside this translation unit can append
/// their own entries before calling `serializeEntity` /
/// `deserializeEntity`.
#include "utils/entity_serializer.h"
#include "animation/skeleton_animator.h"
#include "utils/facial_animation_serializers.h"
#include "utils/physics_animation_serializers.h"
#include "audio/acoustic_probe_component.h"
#include "audio/audio_mixer.h"
#include "audio/audio_occlusion.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "audio/ambient_zone_component.h"
#include "physics/breakable_component.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/light_component.h"
#include "scene/particle_emitter.h"
#include "scene/water_surface.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "core/logger.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_references.h"
#include "utils/material_json.h"
#include "utils/json_field.h"
#include "utils/json_number.h"
#include "utils/mesh_recipe.h"
#include "utils/path_sandbox.h"
#include "utils/procedural_mesh.h"
#include "utils/scene_component_serializers.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <mutex>
#include <string_view>

using json = nlohmann::json;

namespace Vestige
{
namespace EntitySerializer
{

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// @brief Validates a scene-JSON-sourced asset path, so a hostile ``.scene``
///        file can't coerce the engine into loading ``/etc/passwd`` or
///        ``../../../secret``. Returns the raw path on success, empty string
///        on rejection (callers treat empty as "no asset"). (AUDIT H3.)
///
/// Used for every field that names a file, including the ``mesh`` key:
/// getMeshByKey opens a key that is not a built-in shape as an OBJ file.
static std::string sanitizeAssetPath(const std::string& raw, const char* fieldName)
{
    if (!PathSandbox::isSafeRelativeAsset(raw))
    {
        JsonField::warn(std::string("unsafe path rejected for ") + fieldName + ": " + raw);
        return {};
    }
    return raw;
}

static json vec3ToJson(const glm::vec3& v)
{
    return {v.x, v.y, v.z};
}

static json vec4ToJson(const glm::vec4& v)
{
    return {v.x, v.y, v.z, v.w};
}

/// @brief The curve or gradient at @a key; @a fallback when it is missing or an
///        entry of it has a value of the wrong type.
template <typename T>
static T readOverLifetime(const json& j, const char* key, const T& fallback)
{
    const auto it = j.find(key);
    if (it == j.end())
    {
        return fallback;
    }
    if (!it->is_array())
    {
        JsonField::warnUnusable(key);
        return fallback;
    }
    try
    {
        return T::fromJson(*it);
    }
    catch (const json::exception&)
    {
        JsonField::warnUnusable(key);
        return fallback;
    }
}

/// @brief A matrix as 16 numbers, column by column, as glTF writes one.
static json mat4ToJson(const glm::mat4& m)
{
    json numbers = json::array();
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            numbers.push_back(m[column][row]);
        }
    }
    return numbers;
}

/// @brief Reads mat4ToJson()'s form. False unless @a j is 16 finite numbers.
static bool readMat4(const json& j, glm::mat4& out)
{
    if (!j.is_array() || j.size() != 16)
    {
        return false;
    }
    glm::mat4 m(1.0f);
    for (int i = 0; i < 16; ++i)
    {
        if (!JsonNumber::toFloat(j[static_cast<size_t>(i)], m[i / 4][i % 4]))
        {
            return false;
        }
    }
    out = m;
    return true;
}

// ---------------------------------------------------------------------------
// Material serialization
// ---------------------------------------------------------------------------

static std::shared_ptr<Material> deserializeMaterial(
    const json& j, ResourceManager& resources, uint32_t entityId)
{
    // Owned by the entity alone: the named store only empties on clearAll, so a
    // per-entity entry there would outlive the scene that made it.
    auto material = std::make_shared<Material>();
    material->name = "__prefab_mat_" + std::to_string(entityId);
    MaterialJson::apply(j, *material, resources, MaterialJson::TexturePaths::SandboxedRelative);
    return material;
}

// ---------------------------------------------------------------------------
// Mesh renderer (de)serialisation
// ---------------------------------------------------------------------------

static json serializeMeshRenderer(const MeshRenderer& mr, const ResourceManager& resources)
{
    json j;

    if (mr.getMesh())
    {
        // A keyed mesh is saved by its key alone; an editor-built one has no
        // key, so it is saved as the recipe it was built from (3D_E-0967).
        std::string meshKey = resources.findMeshKey(mr.getMesh());
        if (!meshKey.empty())
        {
            j["mesh"] = meshKey;
        }
        else if (const MeshRecipe* recipe = mr.getMesh()->getRecipe())
        {
            j["procedural"] = recipe->toJson();
        }
    }
    else if (!mr.getMissingMesh().empty())
    {
        j["mesh"] = mr.getMissingMesh();
    }

    if (mr.getMaterial())
    {
        j["material"] = MaterialJson::toJson(*mr.getMaterial(), resources);
    }

    j["castsShadow"] = mr.castsShadow();
    j["surfaceMaterial"] = static_cast<int>(mr.surfaceMaterial());
    return j;
}

static void deserializeMeshRenderer(const json& j, Entity& entity, ResourceManager& resources)
{
    std::shared_ptr<Mesh> mesh;
    std::string missing;  // the key of a mesh whose file is not there today
    if (j.contains("mesh"))
    {
        const std::string key = sanitizeAssetPath(
            JsonField::readOr(j, "mesh", std::string()), "mesh");
        if (!key.empty())
        {
            mesh = resources.getMeshByKey(key);
            if (!mesh)
            {
                missing = key;
                Logger::warning("Entity '" + entity.getName() + "': mesh '" + key
                                + "' could not be loaded; it is kept for when the file is back");
            }
        }
    }
    else if (j.contains("procedural"))
    {
        if (const auto recipe = MeshRecipe::fromJson(j["procedural"]))
        {
            mesh = std::make_shared<Mesh>(ProceduralMeshBuilder::build(*recipe));
        }
        else
        {
            JsonField::warn("\"procedural\" is invalid or out of range; there is no mesh");
        }
    }

    std::shared_ptr<Material> material;
    if (const auto saved = j.find("material"); saved != j.end())
    {
        if (saved->is_object())
        {
            material = deserializeMaterial(*saved, resources, entity.getId());
        }
        else
        {
            JsonField::warnUnusable("material");
        }
    }

    if (mesh || !missing.empty())
    {
        auto* mr = entity.addComponent<MeshRenderer>(mesh, material);
        mr->setMissingMesh(missing);
        mr->setCastsShadow(JsonField::readOr(j, "castsShadow", true));
        mr->setSurfaceMaterial(JsonField::readEnumOr(
            j, "surfaceMaterial", SurfaceMaterial::Default, kSurfaceMaterialCount - 1));
    }
}

// ---------------------------------------------------------------------------
// Light-component (de)serialisation
// ---------------------------------------------------------------------------

static json serializeDirectionalLight(const DirectionalLightComponent& comp)
{
    json j;
    j["direction"] = vec3ToJson(comp.light.direction);
    j["ambient"] = vec3ToJson(comp.light.ambient);
    j["diffuse"] = vec3ToJson(comp.light.diffuse);
    j["specular"] = vec3ToJson(comp.light.specular);
    return j;
}

static void deserializeDirectionalLight(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<DirectionalLightComponent>();
    comp->light.direction = JsonField::readVecOr(j, "direction", glm::vec3(-0.2f, -1.0f, -0.3f));
    comp->light.ambient = JsonField::readVecOr(j, "ambient", glm::vec3(0.1f));
    comp->light.diffuse = JsonField::readVecOr(j, "diffuse", glm::vec3(0.8f));
    comp->light.specular = JsonField::readVecOr(j, "specular", glm::vec3(1.0f));
}

static json serializePointLight(const PointLightComponent& comp)
{
    json j;
    j["ambient"] = vec3ToJson(comp.light.ambient);
    j["diffuse"] = vec3ToJson(comp.light.diffuse);
    j["specular"] = vec3ToJson(comp.light.specular);
    j["constant"] = comp.light.constant;
    j["linear"] = comp.light.linear;
    j["quadratic"] = comp.light.quadratic;
    j["castsShadow"] = comp.light.castsShadow;
    return j;
}

static void deserializePointLight(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<PointLightComponent>();
    comp->light.ambient = JsonField::readVecOr(j, "ambient", glm::vec3(0.05f));
    comp->light.diffuse = JsonField::readVecOr(j, "diffuse", glm::vec3(0.8f));
    comp->light.specular = JsonField::readVecOr(j, "specular", glm::vec3(1.0f));
    comp->light.constant = JsonField::readOr(j, "constant", 1.0f);
    comp->light.linear = JsonField::readOr(j, "linear", 0.09f);
    comp->light.quadratic = JsonField::readOr(j, "quadratic", 0.032f);
    comp->light.castsShadow = JsonField::readOr(j, "castsShadow", false);
}

static json serializeSpotLight(const SpotLightComponent& comp)
{
    json j;
    j["direction"] = vec3ToJson(comp.light.direction);
    j["ambient"] = vec3ToJson(comp.light.ambient);
    j["diffuse"] = vec3ToJson(comp.light.diffuse);
    j["specular"] = vec3ToJson(comp.light.specular);
    j["innerCutoff"] = comp.light.innerCutoff;
    j["outerCutoff"] = comp.light.outerCutoff;
    j["constant"] = comp.light.constant;
    j["linear"] = comp.light.linear;
    j["quadratic"] = comp.light.quadratic;
    return j;
}

static void deserializeSpotLight(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<SpotLightComponent>();
    comp->light.direction = JsonField::readVecOr(j, "direction", glm::vec3(0.0f, -1.0f, 0.0f));
    comp->light.ambient = JsonField::readVecOr(j, "ambient", glm::vec3(0.0f));
    comp->light.diffuse = JsonField::readVecOr(j, "diffuse", glm::vec3(1.0f));
    comp->light.specular = JsonField::readVecOr(j, "specular", glm::vec3(1.0f));
    comp->light.innerCutoff = JsonField::readOr(j, "innerCutoff", 0.9763f);
    comp->light.outerCutoff = JsonField::readOr(j, "outerCutoff", 0.9659f);
    comp->light.constant = JsonField::readOr(j, "constant", 1.0f);
    comp->light.linear = JsonField::readOr(j, "linear", 0.09f);
    comp->light.quadratic = JsonField::readOr(j, "quadratic", 0.032f);
}

static json serializeEmissiveLight(const EmissiveLightComponent& comp)
{
    json j;
    j["lightRadius"] = comp.lightRadius;
    j["lightIntensity"] = comp.lightIntensity;
    j["overrideColor"] = vec3ToJson(comp.overrideColor);
    return j;
}

static void deserializeEmissiveLight(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<EmissiveLightComponent>();
    comp->lightRadius = JsonField::readOr(j, "lightRadius", 5.0f);
    comp->lightIntensity = JsonField::readOr(j, "lightIntensity", 1.0f);
    comp->overrideColor = JsonField::readVecOr(j, "overrideColor", glm::vec3(0.0f));
}

// ---------------------------------------------------------------------------
// Particle emitter (de)serialisation
// ---------------------------------------------------------------------------

static std::string shapeToString(ParticleEmitterConfig::Shape shape)
{
    switch (shape)
    {
        case ParticleEmitterConfig::Shape::POINT: return "point";
        case ParticleEmitterConfig::Shape::SPHERE: return "sphere";
        case ParticleEmitterConfig::Shape::CONE: return "cone";
        case ParticleEmitterConfig::Shape::BOX: return "box";
    }
    return "point";
}

static ParticleEmitterConfig::Shape stringToShape(const std::string& s)
{
    if (s == "sphere") return ParticleEmitterConfig::Shape::SPHERE;
    if (s == "cone") return ParticleEmitterConfig::Shape::CONE;
    if (s == "box") return ParticleEmitterConfig::Shape::BOX;
    return ParticleEmitterConfig::Shape::POINT;
}

static json serializeParticleEmitter(const ParticleEmitterComponent& comp)
{
    json j;
    const auto& cfg = comp.getConfig();

    j["emissionRate"] = cfg.emissionRate;
    j["maxParticles"] = cfg.maxParticles;
    j["looping"] = cfg.looping;
    j["duration"] = cfg.duration;

    j["startLifetimeMin"] = cfg.startLifetimeMin;
    j["startLifetimeMax"] = cfg.startLifetimeMax;
    j["startSpeedMin"] = cfg.startSpeedMin;
    j["startSpeedMax"] = cfg.startSpeedMax;
    j["startSizeMin"] = cfg.startSizeMin;
    j["startSizeMax"] = cfg.startSizeMax;
    j["startColor"] = vec4ToJson(cfg.startColor);

    j["gravity"] = vec3ToJson(cfg.gravity);

    j["shape"] = shapeToString(cfg.shape);
    j["shapeRadius"] = cfg.shapeRadius;
    j["shapeConeAngle"] = cfg.shapeConeAngle;
    j["shapeBoxSize"] = vec3ToJson(cfg.shapeBoxSize);

    // Over-lifetime
    j["useColorOverLifetime"] = cfg.useColorOverLifetime;
    if (cfg.useColorOverLifetime)
    {
        j["colorOverLifetime"] = cfg.colorOverLifetime.toJson();
    }

    j["useSizeOverLifetime"] = cfg.useSizeOverLifetime;
    if (cfg.useSizeOverLifetime)
    {
        j["sizeOverLifetime"] = cfg.sizeOverLifetime.toJson();
    }

    j["useSpeedOverLifetime"] = cfg.useSpeedOverLifetime;
    if (cfg.useSpeedOverLifetime)
    {
        j["speedOverLifetime"] = cfg.speedOverLifetime.toJson();
    }

    j["blendMode"] = (cfg.blendMode == ParticleEmitterConfig::BlendMode::ADDITIVE)
                         ? "additive" : "alphaBlend";

    if (!cfg.texturePath.empty())
    {
        j["texturePath"] = cfg.texturePath;
    }

    // Light coupling
    if (cfg.emitsLight)
    {
        j["emitsLight"] = true;
        j["lightColor"] = vec3ToJson(cfg.lightColor);
        j["lightRange"] = cfg.lightRange;
        j["lightIntensity"] = cfg.lightIntensity;
        j["flickerSpeed"] = cfg.flickerSpeed;
    }

    return j;
}

static void applyParticleEmitter(const json& j, ParticleEmitterComponent& comp)
{
    auto& cfg = comp.getConfig();

    cfg.emissionRate = JsonField::readInRange(j, "emissionRate", cfg.emissionRate,
                                              0.0f, ParticleEmitterConfig::MAX_EMISSION_RATE);
    cfg.maxParticles = JsonField::readInRange(j, "maxParticles", cfg.maxParticles,
                                              1, ParticleEmitterConfig::MAX_PARTICLES);
    cfg.looping = JsonField::readOr(j, "looping", cfg.looping);
    cfg.duration = JsonField::readOr(j, "duration", cfg.duration);

    cfg.startLifetimeMin = JsonField::readOr(j, "startLifetimeMin", cfg.startLifetimeMin);
    cfg.startLifetimeMax = JsonField::readOr(j, "startLifetimeMax", cfg.startLifetimeMax);
    cfg.startSpeedMin = JsonField::readOr(j, "startSpeedMin", cfg.startSpeedMin);
    cfg.startSpeedMax = JsonField::readOr(j, "startSpeedMax", cfg.startSpeedMax);
    cfg.startSizeMin = JsonField::readOr(j, "startSizeMin", cfg.startSizeMin);
    cfg.startSizeMax = JsonField::readOr(j, "startSizeMax", cfg.startSizeMax);
    // The spawn code draws between each pair, which needs min <= max.
    const auto putInOrder = [](const char* lowKey, float& low, float& high)
    {
        if (low > high)
        {
            JsonField::warn(std::string("\"") + lowKey + "\" is above its maximum; the two are swapped");
            std::swap(low, high);
        }
    };
    putInOrder("startLifetimeMin", cfg.startLifetimeMin, cfg.startLifetimeMax);
    putInOrder("startSpeedMin", cfg.startSpeedMin, cfg.startSpeedMax);
    putInOrder("startSizeMin", cfg.startSizeMin, cfg.startSizeMax);
    cfg.startColor = JsonField::readVecOr(j, "startColor", cfg.startColor);

    cfg.gravity = JsonField::readVecOr(j, "gravity", cfg.gravity);

    const std::string shape = JsonField::readOr(j, "shape", shapeToString(cfg.shape));
    cfg.shape = stringToShape(shape);
    JsonField::checkName("shape", shape, shapeToString(cfg.shape));
    cfg.shapeRadius = JsonField::readOr(j, "shapeRadius", cfg.shapeRadius);
    cfg.shapeConeAngle = JsonField::readOr(j, "shapeConeAngle", cfg.shapeConeAngle);
    cfg.shapeBoxSize = JsonField::readVecOr(j, "shapeBoxSize", cfg.shapeBoxSize);
    const ParticleEmitterConfig fromFile = cfg;
    cfg.clampShape();
    if (cfg.shapeRadius != fromFile.shapeRadius)
    {
        JsonField::warnLimited("shapeRadius");
    }
    if (cfg.shapeConeAngle != fromFile.shapeConeAngle)
    {
        JsonField::warnLimited("shapeConeAngle");
    }
    if (cfg.shapeBoxSize != fromFile.shapeBoxSize)
    {
        JsonField::warnLimited("shapeBoxSize");
    }

    // Over-lifetime
    cfg.useColorOverLifetime = JsonField::readOr(j, "useColorOverLifetime", false);
    cfg.colorOverLifetime = readOverLifetime(j, "colorOverLifetime", cfg.colorOverLifetime);

    cfg.useSizeOverLifetime = JsonField::readOr(j, "useSizeOverLifetime", false);
    cfg.sizeOverLifetime = readOverLifetime(j, "sizeOverLifetime", cfg.sizeOverLifetime);

    cfg.useSpeedOverLifetime = JsonField::readOr(j, "useSpeedOverLifetime", false);
    cfg.speedOverLifetime = readOverLifetime(j, "speedOverLifetime", cfg.speedOverLifetime);

    std::string blend = JsonField::readOr(j, "blendMode", std::string("additive"));
    cfg.blendMode = (blend == "alphaBlend")
                        ? ParticleEmitterConfig::BlendMode::ALPHA_BLEND
                        : ParticleEmitterConfig::BlendMode::ADDITIVE;
    JsonField::checkName("blendMode", blend, blend == "alphaBlend" ? "alphaBlend" : "additive");

    cfg.texturePath = sanitizeAssetPath(JsonField::readOr(j, "texturePath", std::string("")), "texturePath");

    // Light coupling
    cfg.emitsLight = JsonField::readOr(j, "emitsLight", false);
    cfg.lightColor = JsonField::readVecOr(j, "lightColor", cfg.lightColor);
    cfg.lightRange = JsonField::readInRange(j, "lightRange", cfg.lightRange,
                                            ParticleEmitterConfig::MIN_LIGHT_RANGE,
                                            std::numeric_limits<float>::max());
    cfg.lightIntensity = JsonField::readOr(j, "lightIntensity", cfg.lightIntensity);
    cfg.flickerSpeed = JsonField::readOr(j, "flickerSpeed", cfg.flickerSpeed);
}

static void deserializeParticleEmitter(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<ParticleEmitterComponent>();
    applyParticleEmitter(j, *comp);
}

// ---------------------------------------------------------------------------
// Water surface (de)serialisation
// ---------------------------------------------------------------------------

static const char* waterReflectionToString(WaterReflectionMode mode)
{
    switch (mode)
    {
        case WaterReflectionMode::NONE:    return "None";
        case WaterReflectionMode::PLANAR:  return "Planar";
        case WaterReflectionMode::CUBEMAP: return "Cubemap";
    }
    return "Planar";
}

/// @a fallback for a name this build does not know.
static WaterReflectionMode waterReflectionFromString(const std::string& name,
                                                     WaterReflectionMode fallback)
{
    for (const WaterReflectionMode mode : {WaterReflectionMode::NONE, WaterReflectionMode::PLANAR,
                                           WaterReflectionMode::CUBEMAP})
    {
        if (name == waterReflectionToString(mode))
        {
            return mode;
        }
    }
    return fallback;
}

static json serializeWaterSurface(const WaterSurfaceComponent& comp)
{
    json j;
    const auto& cfg = comp.getConfig();

    j["width"] = cfg.width;
    j["depth"] = cfg.depth;
    j["gridResolution"] = cfg.gridResolution;
    j["numWaves"] = cfg.numWaves;

    json waves = json::array();
    for (int i = 0; i < cfg.numWaves && i < WaterSurfaceConfig::MAX_WAVES; ++i)
    {
        json w;
        w["amplitude"] = cfg.waves[i].amplitude;
        w["wavelength"] = cfg.waves[i].wavelength;
        w["speed"] = cfg.waves[i].speed;
        w["direction"] = cfg.waves[i].direction;
        waves.push_back(w);
    }
    j["waves"] = waves;

    j["shallowColor"] = vec4ToJson(cfg.shallowColor);
    j["deepColor"] = vec4ToJson(cfg.deepColor);
    j["depthDistance"] = cfg.depthDistance;
    j["refractionStrength"] = cfg.refractionStrength;
    j["normalStrength"] = cfg.normalStrength;
    j["dudvStrength"] = cfg.dudvStrength;
    j["flowSpeed"] = cfg.flowSpeed;
    j["specularPower"] = cfg.specularPower;
    j["reflectionMode"] = waterReflectionToString(cfg.reflectionMode);
    j["reflectionResolutionScale"] = cfg.reflectionResolutionScale;
    j["refractionEnabled"] = cfg.refractionEnabled;
    j["causticsEnabled"] = cfg.causticsEnabled;
    j["causticsIntensity"] = cfg.causticsIntensity;
    j["causticsScale"] = cfg.causticsScale;
    j["qualityTier"] = cfg.qualityTier;
    j["windDrivenAmplitude"] = cfg.windDrivenAmplitude;
    j["turbidity"] = cfg.turbidity;

    return j;
}

static void applyWaterSurface(const json& j, WaterSurfaceComponent& comp)
{
    auto& cfg = comp.getConfig();

    cfg.width = JsonField::readOr(j, "width", cfg.width);
    cfg.depth = JsonField::readOr(j, "depth", cfg.depth);
    cfg.gridResolution = JsonField::readInRange(j, "gridResolution", cfg.gridResolution,
                                                WaterSurfaceConfig::MIN_GRID_RESOLUTION,
                                                WaterSurfaceConfig::MAX_GRID_RESOLUTION);
    cfg.numWaves = JsonField::readInRange(j, "numWaves", cfg.numWaves,
                                          0, WaterSurfaceConfig::MAX_WAVES);

    const json& waves = JsonField::arrayAt(j, "waves");
    if (waves.size() > static_cast<size_t>(WaterSurfaceConfig::MAX_WAVES))
    {
        JsonField::warn("\"waves\" is cut short: too many entries");
    }
    const int waveCount = static_cast<int>(
        std::min(waves.size(), static_cast<size_t>(WaterSurfaceConfig::MAX_WAVES)));
    for (int i = 0; i < waveCount; ++i)
    {
        const auto& w = waves[static_cast<size_t>(i)];
        if (!w.is_object())
        {
            JsonField::warnUnusable("waves");
            continue;
        }
        cfg.waves[i].amplitude = JsonField::readOr(w, "amplitude", cfg.waves[i].amplitude);
        cfg.waves[i].wavelength = JsonField::readInRange(w, "wavelength", cfg.waves[i].wavelength,
                                                         WaterSurfaceConfig::MIN_WAVELENGTH,
                                                         std::numeric_limits<float>::max());
        cfg.waves[i].speed = JsonField::readOr(w, "speed", cfg.waves[i].speed);
        cfg.waves[i].direction = JsonField::readOr(w, "direction", cfg.waves[i].direction);
    }

    cfg.shallowColor = JsonField::readVecOr(j, "shallowColor", cfg.shallowColor);
    cfg.deepColor = JsonField::readVecOr(j, "deepColor", cfg.deepColor);
    cfg.depthDistance = JsonField::readOr(j, "depthDistance", cfg.depthDistance);
    cfg.refractionStrength = JsonField::readOr(j, "refractionStrength", cfg.refractionStrength);
    cfg.normalStrength = JsonField::readOr(j, "normalStrength", cfg.normalStrength);
    cfg.dudvStrength = JsonField::readOr(j, "dudvStrength", cfg.dudvStrength);
    cfg.flowSpeed = JsonField::readOr(j, "flowSpeed", cfg.flowSpeed);
    cfg.specularPower = JsonField::readOr(j, "specularPower", cfg.specularPower);
    // A scene saved before these two were kept has neither, and keeps the defaults.
    const std::string reflection = JsonField::readOr(
        j, "reflectionMode", std::string(waterReflectionToString(cfg.reflectionMode)));
    cfg.reflectionMode = waterReflectionFromString(reflection, cfg.reflectionMode);
    JsonField::checkName("reflectionMode", reflection, waterReflectionToString(cfg.reflectionMode));
    cfg.reflectionResolutionScale = JsonField::readOr(j, "reflectionResolutionScale",
                                             cfg.reflectionResolutionScale);
    cfg.refractionEnabled = JsonField::readOr(j, "refractionEnabled", cfg.refractionEnabled);
    cfg.causticsEnabled = JsonField::readOr(j, "causticsEnabled", cfg.causticsEnabled);
    cfg.causticsIntensity = JsonField::readOr(j, "causticsIntensity", cfg.causticsIntensity);
    cfg.causticsScale = JsonField::readOr(j, "causticsScale", cfg.causticsScale);
    cfg.qualityTier = JsonField::readOr(j, "qualityTier", cfg.qualityTier);
    cfg.windDrivenAmplitude = JsonField::readOr(j, "windDrivenAmplitude", cfg.windDrivenAmplitude);
    cfg.turbidity = JsonField::readOr(j, "turbidity", cfg.turbidity);
}

static void deserializeWaterSurface(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<WaterSurfaceComponent>();
    applyWaterSurface(j, *comp);
}

// ---------------------------------------------------------------------------
// AudioSource (de)serialisation
// ---------------------------------------------------------------------------
//
// Each enum is saved as the audio module's own label for it.

/// @brief The enum value whose label is the string @p key holds; @p fallback
///        when the field is absent or, with a warning, names no value.
/// @param labelOf The audio module's label function: "Unknown" past the last value.
template <typename E>
static E readAudioLabel(const json& j, const char* key, const char* (*labelOf)(E), E fallback)
{
    const std::string wanted = JsonField::readOr(j, key, std::string(labelOf(fallback)));
    for (int i = 0; std::string_view(labelOf(static_cast<E>(i))) != "Unknown"; ++i)
    {
        if (wanted == labelOf(static_cast<E>(i)))
        {
            return static_cast<E>(i);
        }
    }
    JsonField::checkName(key, wanted, labelOf(fallback));
    return fallback;
}

// A missing or unknown label keeps @p fallback, the component default
// (InverseDistance): None would make a misspelt source audible at any distance.
static AttenuationModel readAttenuationModel(const json& j, AttenuationModel fallback)
{
    if (!j.contains("attenuationModel"))
    {
        return fallback;
    }
    const std::string label = JsonField::readOr(j, "attenuationModel",
                                                std::string(attenuationModelLabel(fallback)));
    AttenuationModel model = fallback;
    if (!attenuationModelFromLabel(label, model))
    {
        JsonField::checkName("attenuationModel", label, attenuationModelLabel(fallback));
    }
    return model;
}

static json serializeAudioSource(const AudioSourceComponent& comp)
{
    json j;
    j["clipPath"]          = comp.clipPath;
    j["volume"]            = comp.volume;
    j["bus"]               = audioBusLabel(comp.bus);
    j["pitch"]             = comp.pitch;
    j["minDistance"]       = comp.minDistance;
    j["maxDistance"]       = comp.maxDistance;
    j["rolloffFactor"]     = comp.rolloffFactor;
    j["attenuationModel"]  = attenuationModelLabel(comp.attenuationModel);
    j["velocity"]          = vec3ToJson(comp.velocity);
    j["occlusionMaterial"] = occlusionMaterialLabel(comp.occlusionMaterial);
    j["occlusionFraction"] = comp.occlusionFraction;
    j["loop"]              = comp.loop;
    j["autoPlay"]          = comp.autoPlay;
    j["spatial"]           = comp.spatial;
    j["priority"]          = soundPriorityLabel(comp.priority);
    return j;
}

static void deserializeAudioSource(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<AudioSourceComponent>();
    comp->clipPath      = sanitizeAssetPath(JsonField::readOr(j, "clipPath", std::string("")), "clipPath");
    comp->volume        = JsonField::readOr(j, "volume", 1.0f);
    comp->bus           = readAudioLabel(j, "bus", audioBusLabel, AudioBus::Sfx);
    comp->pitch         = JsonField::readOr(j, "pitch", 1.0f);
    comp->minDistance   = JsonField::readOr(j, "minDistance", 1.0f);
    comp->maxDistance   = JsonField::readOr(j, "maxDistance", 50.0f);
    comp->rolloffFactor = JsonField::readOr(j, "rolloffFactor", 1.0f);
    comp->attenuationModel = readAttenuationModel(j, comp->attenuationModel);
    comp->velocity          = JsonField::readVecOr(j, "velocity", glm::vec3(0.0f));
    comp->occlusionMaterial = readAudioLabel(j, "occlusionMaterial", occlusionMaterialLabel,
                                             AudioOcclusionMaterialPreset::Air);
    comp->occlusionFraction = JsonField::readOr(j, "occlusionFraction", 0.0f);
    comp->loop     = JsonField::readOr(j, "loop", false);
    comp->autoPlay = JsonField::readOr(j, "autoPlay", false);
    comp->spatial  = JsonField::readOr(j, "spatial", true);
    comp->priority = readAudioLabel(j, "priority", soundPriorityLabel, SoundPriority::Normal);
}

static json serializeReverbZone(const ReverbZoneComponent& comp)
{
    json j;
    j["coreRadius"]  = comp.coreRadius;
    j["falloffBand"] = comp.falloffBand;
    j["preset"]      = reverbPresetLabel(comp.preset);
    j["irPath"]      = comp.irPath;
    j["wetGain"]     = comp.wetGain;
    return j;
}

static void deserializeReverbZone(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<ReverbZoneComponent>();
    comp->coreRadius  = JsonField::readOr(j, "coreRadius", 5.0f);
    comp->falloffBand = JsonField::readOr(j, "falloffBand", 2.0f);
    comp->preset      = readAudioLabel(j, "preset", reverbPresetLabel, ReverbPreset::Generic);
    comp->irPath      = sanitizeAssetPath(JsonField::readOr(j, "irPath", std::string("")), "irPath");
    comp->wetGain     = JsonField::readOr(j, "wetGain", 0.30f);
}

static json serializeAmbientZone(const AmbientZoneComponent& comp)
{
    json j;
    j["clipPath"]           = comp.zone.clipPath;
    j["coreRadius"]         = comp.zone.coreRadius;
    j["falloffBand"]        = comp.zone.falloffBand;
    j["maxVolume"]          = comp.zone.maxVolume;
    j["priority"]           = comp.zone.priority;
    j["windows"]            = comp.windows;
    j["oneShotClips"]       = comp.oneShotClips;
    j["oneShotVolume"]      = comp.oneShotVolume;
    j["minIntervalSeconds"] = comp.minIntervalSeconds;
    j["maxIntervalSeconds"] = comp.maxIntervalSeconds;
    return j;
}

static void deserializeAmbientZone(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<AmbientZoneComponent>();
    const AmbientZoneComponent defaults;
    comp->zone.clipPath    = sanitizeAssetPath(JsonField::readOr(j, "clipPath", defaults.zone.clipPath),
                                               "clipPath");
    comp->zone.coreRadius  = JsonField::readOr(j, "coreRadius", defaults.zone.coreRadius);
    comp->zone.falloffBand = JsonField::readOr(j, "falloffBand", defaults.zone.falloffBand);
    comp->zone.maxVolume   = JsonField::readOr(j, "maxVolume", defaults.zone.maxVolume);
    comp->zone.priority    = JsonField::readOr(j, "priority", defaults.zone.priority);
    comp->windows          = JsonField::readOr(j, "windows", defaults.windows);
    comp->oneShotClips.clear();
    for (const json& clip : JsonField::arrayAt(j, "oneShotClips"))
    {
        if (!clip.is_string())
        {
            JsonField::warnUnusable("oneShotClips");
            continue;
        }
        const std::string safe = sanitizeAssetPath(clip.get<std::string>(), "oneShotClips");
        if (!safe.empty())
        {
            comp->oneShotClips.push_back(safe);
        }
    }
    comp->oneShotVolume    = JsonField::readOr(j, "oneShotVolume", defaults.oneShotVolume);
    comp->minIntervalSeconds = JsonField::readOr(j, "minIntervalSeconds", defaults.minIntervalSeconds);
    comp->maxIntervalSeconds = JsonField::readOr(j, "maxIntervalSeconds", defaults.maxIntervalSeconds);
}

static json serializeAcousticProbe(const AcousticProbeComponent& comp)
{
    json j;
    j["influenceRadius"] = comp.influenceRadius;
    j["bakedIrPath"]     = comp.bakedIrPath;
    return j;
}

static void deserializeAcousticProbe(const json& j, Entity& entity, ResourceManager&)
{
    auto* comp = entity.addComponent<AcousticProbeComponent>();
    comp->influenceRadius = JsonField::readOr(j, "influenceRadius", 10.0f);
    comp->bakedIrPath     = sanitizeAssetPath(JsonField::readOr(j, "bakedIrPath", std::string("")),
                                              "bakedIrPath");
}

// ---------------------------------------------------------------------------
// Built-in registry population
// ---------------------------------------------------------------------------
//
// Wraps each concrete component's (de)serialiser in a
// ComponentSerializerRegistry entry. The registration order also
// determines the order keys appear in the serialised `components`
// dict — new types should append rather than insert.
void ensureBuiltinsRegistered()
{
    static std::once_flag flag;
    std::call_once(flag, []()
    {
        auto& reg = ComponentSerializerRegistry::instance();

        reg.registerEntry({
            "MeshRenderer",
            [](const Entity& e, const ResourceManager& r) -> json {
                auto* c = e.getComponent<MeshRenderer>();
                return c ? serializeMeshRenderer(*c, r) : json();
            },
            deserializeMeshRenderer,
            {},
            ComponentTypeId::get<MeshRenderer>()
        });

        reg.registerEntry({
            "DirectionalLight",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<DirectionalLightComponent>();
                return c ? serializeDirectionalLight(*c) : json();
            },
            deserializeDirectionalLight,
            {},
            ComponentTypeId::get<DirectionalLightComponent>()
        });

        reg.registerEntry({
            "PointLight",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<PointLightComponent>();
                return c ? serializePointLight(*c) : json();
            },
            deserializePointLight,
            {},
            ComponentTypeId::get<PointLightComponent>()
        });

        reg.registerEntry({
            "SpotLight",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<SpotLightComponent>();
                return c ? serializeSpotLight(*c) : json();
            },
            deserializeSpotLight,
            {},
            ComponentTypeId::get<SpotLightComponent>()
        });

        reg.registerEntry({
            "EmissiveLight",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<EmissiveLightComponent>();
                return c ? serializeEmissiveLight(*c) : json();
            },
            deserializeEmissiveLight,
            {},
            ComponentTypeId::get<EmissiveLightComponent>()
        });

        reg.registerEntry({
            "ParticleEmitter",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<ParticleEmitterComponent>();
                return c ? serializeParticleEmitter(*c) : json();
            },
            deserializeParticleEmitter,
            {},
            ComponentTypeId::get<ParticleEmitterComponent>()
        });

        reg.registerEntry({
            "WaterSurface",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<WaterSurfaceComponent>();
                return c ? serializeWaterSurface(*c) : json();
            },
            deserializeWaterSurface,
            {},
            ComponentTypeId::get<WaterSurfaceComponent>()
        });

        reg.registerEntry({
            "AudioSource",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<AudioSourceComponent>();
                return c ? serializeAudioSource(*c) : json();
            },
            deserializeAudioSource,
            {},
            ComponentTypeId::get<AudioSourceComponent>()
        });

        reg.registerEntry({
            "ReverbZone",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<ReverbZoneComponent>();
                return c ? serializeReverbZone(*c) : json();
            },
            deserializeReverbZone,
            {},
            ComponentTypeId::get<ReverbZoneComponent>()
        });

        reg.registerEntry({
            "AmbientZone",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<AmbientZoneComponent>();
                return c ? serializeAmbientZone(*c) : json();
            },
            deserializeAmbientZone,
            {},
            ComponentTypeId::get<AmbientZoneComponent>()
        });

        reg.registerEntry({
            "AcousticProbe",
            [](const Entity& e, const ResourceManager&) -> json {
                auto* c = e.getComponent<AcousticProbeComponent>();
                return c ? serializeAcousticProbe(*c) : json();
            },
            deserializeAcousticProbe,
            {},
            ComponentTypeId::get<AcousticProbeComponent>()
        });

        registerPhysicsAnimationSerializers(reg);
        registerFacialAnimationSerializers(reg);
        registerSceneComponentSerializers(reg);
    });
}

// ---------------------------------------------------------------------------
// Main serialize
// ---------------------------------------------------------------------------

/// @brief True when the author switched @a entry's component of @a entity off.
static bool isSwitchedOff(const Entity& entity, const ComponentSerializerRegistry::Entry& entry)
{
    const Component* component =
        entry.componentType ? entity.findComponent(*entry.componentType) : nullptr;
    if (!component || component->isEnabled())
    {
        return false;
    }
    // Play itself switches some components off until it ends. A scene saved in
    // between holds the object unbroken, the character standing and whole.
    const bool isMesh = entry.componentType == ComponentTypeId::get<MeshRenderer>();
    const bool isBody = entry.componentType == ComponentTypeId::get<RigidBody>();
    const auto* breakable = entity.getComponent<BreakableComponent>();
    if (breakable && breakable->isFractured() && (isMesh || isBody))
    {
        return false;
    }
    if (isMesh)
    {
        return !entity.getComponent<MeshRenderer>()->isCutAway();
    }
    const auto* ragdoll = entity.getComponent<RagdollComponent>();
    return !(isBody && ragdoll && ragdoll->isOwnBodyOff());
}

/// @param numbers What a file writes for each entity another one names. Null
///        for the Play copy, which keeps every entity's own id instead.
/// @param activeCameraEntityId See serializeEntities(); 0 marks none.
static json serializeEntityTree(const Entity& entity, const ResourceManager& resources,
                                const EntityReferences::FileNumbers* numbers,
                                uint32_t activeCameraEntityId)
{
    json j;

    if (!numbers)
    {
        // Snapshot-only: a scene file keeps no ids (3D_E-1367).
        j["id"] = entity.getId();
    }
    else if (const auto number = numbers->find(entity.getId()); number != numbers->end())
    {
        j["refId"] = number->second;
    }
    j["name"] = entity.getName();
    if (activeCameraEntityId != 0 && entity.getId() == activeCameraEntityId)
    {
        j["activeCamera"] = true;  // absent means no, as in a file saved before it was kept
    }

    // Transform
    json transform;
    transform["position"] = vec3ToJson(entity.transform.position);
    transform["rotation"] = vec3ToJson(entity.transform.rotation);
    transform["scale"] = vec3ToJson(entity.transform.scale);
    if (entity.transform.hasMatrixOverride())
    {
        // It is the pose instead of the three above: an imported model's nodes
        // have only this.
        transform["matrix"] = mat4ToJson(entity.transform.getLocalMatrix());
    }
    j["transform"] = transform;

    // Entity state
    j["visible"] = entity.isVisible();
    j["locked"] = entity.isLocked();
    if (!entity.isActive())
    {
        j["active"] = false;  // absent means on, as in a file saved before it was kept
    }

    // Components — registry-driven dispatch. We also count the hits
    // so we can detect the Phase 10.9 F12 "entity owns a component
    // type no one registered with the ComponentSerializerRegistry"
    // case. Those components are dropped from the serialised output;
    // a loud warning here is the difference between a scene file
    // that quietly loses ClothComponent / RigidBody / CameraComponent
    // on save and one whose operator can see the data loss happening.
    json components = json::object();
    std::size_t registeredHits = 0;
    for (const auto& entry : ComponentSerializerRegistry::instance().entries())
    {
        json compJson = entry.trySerialize(entity, resources);
        if (!compJson.is_null())
        {
            if (isSwitchedOff(entity, entry))
            {
                compJson["enabled"] = false;  // absent means on, as in an older file
            }
            components[entry.typeName] = std::move(compJson);
            ++registeredHits;
        }
    }
    if (numbers)
    {
        EntityReferences::writeFileNumbers(components, *numbers, entity.getName());
    }
    if (!components.empty())
    {
        j["components"] = std::move(components);
    }

    // Left out on purpose: the face system adds one to a face that has none.
    const auto* animator = entity.getComponent<SkeletonAnimator>();
    if (animator && animator->isWeightCarrier())
    {
        ++registeredHits;
    }

    const std::size_t totalComponents = entity.getComponentTypeIds().size();
    if (totalComponents > registeredHits)
    {
        const std::size_t droppedCount = totalComponents - registeredHits;
        Logger::warning(
            "EntitySerializer: entity '" + entity.getName() + "' has " +
            std::to_string(droppedCount) +
            " component(s) whose type is not registered with "
            "ComponentSerializerRegistry — silently dropped from the "
            "serialised output. Register via "
            "ComponentSerializerRegistry::instance().registerEntry(...).");
    }

    // Children (recursive)
    const auto& children = entity.getChildren();
    if (!children.empty())
    {
        json childArray = json::array();
        for (const auto& child : children)
        {
            if (child->isTransient())
            {
                continue;
            }
            childArray.push_back(serializeEntityTree(*child, resources, numbers,
                                                     activeCameraEntityId));
        }
        j["children"] = std::move(childArray);
    }

    return j;
}

json serializeEntity(const Entity& entity, const ResourceManager& resources)
{
    return serializeEntities({&entity}, resources).front();
}

json serializeEntities(const std::vector<const Entity*>& entities, const ResourceManager& resources,
                       uint32_t activeCameraEntityId)
{
    ensureBuiltinsRegistered();
    const EntityReferences::FileNumbers numbers = EntityReferences::numberTargets(entities);
    json array = json::array();
    for (const Entity* entity : entities)
    {
        array.push_back(serializeEntityTree(*entity, resources, &numbers, activeCameraEntityId));
    }
    return array;
}

json serializeEntityWithIds(const Entity& entity, const ResourceManager& resources)
{
    ensureBuiltinsRegistered();
    return serializeEntityTree(entity, resources, /*numbers=*/nullptr, /*activeCameraEntityId=*/0);
}

// ---------------------------------------------------------------------------
// Main deserialize
// ---------------------------------------------------------------------------

/// @brief Maximum nesting depth for the entity tree on deserialise.
///
/// Phase 10.9 Slice 5 D7: a JSON document of nested
/// `{"children":[{"children":[...]}]}` blocks can blow the default 8 MB
/// stack at depths around a few hundred entries — stack-bomb DoS. 128
/// is well above any realistic scene-graph depth (Sponza is ~5,
/// CesiumMan ~15) yet far below the stack-frame budget.
static constexpr int kMaxEntityRecursionDepth = 128;

/// @brief How many files @a entity names and could not load.
static int countMissingAssets(const Entity& entity)
{
    const auto* mr = entity.getComponent<MeshRenderer>();
    if (!mr)
    {
        return 0;
    }
    int missing = mr->getMissingMesh().empty() ? 0 : 1;
    if (const auto& material = mr->getMaterial())
    {
        missing += static_cast<int>(material->missingTextures.size());
    }
    return missing;
}

/// @brief Reads one saved component into @a entity.
static void deserializeComponent(const ComponentSerializerRegistry::Entry& entry, const json& j,
                                 Entity& entity, ResourceManager& resources)
{
    const JsonField::Scope scope("entity '" + entity.getName() + "', " + entry.typeName);
    try
    {
        entry.deserialize(j, entity, resources);
        Component* component =
            entry.componentType ? entity.findComponent(*entry.componentType) : nullptr;
        if (component)
        {
            component->setEnabled(JsonField::readOr(j, "enabled", true));
        }
    }
    catch (const json::exception& e)
    {
        // A component registered elsewhere may read its fields without JsonField.
        JsonField::warn(std::string("only partly read: ") + e.what());
    }
}

/// @param references Collects links between entities for a file, whose ids are
///        new. Null for the Play copy, which gives each entity its own id back.
static Entity* deserializeEntityRecursive(
    const json& j, Scene& scene, ResourceManager& resources, Entity* parent,
    int depth, EntityReferences::Loader* references)
{
    if (depth > kMaxEntityRecursionDepth)
    {
        Logger::error("EntitySerializer: nesting depth exceeds "
            + std::to_string(kMaxEntityRecursionDepth) + " — rejecting");
        return nullptr;
    }

    if (!j.is_object())
    {
        Logger::error("EntitySerializer: expected JSON object");
        return nullptr;
    }

    JsonField::Scope scope("an entity");
    const std::string name = JsonField::readOr(j, "name", std::string("Entity"));
    scope.rename("entity '" + name + "'");

    // Create entity — as child of parent, or as root-level scene entity
    Entity* entity = nullptr;
    if (parent)
    {
        auto newEntity = std::make_unique<Entity>(name);
        entity = parent->addChild(std::move(newEntity));
    }
    else
    {
        entity = scene.createEntity(name);
    }

    if (!references && j.contains("id") && j["id"].is_number_unsigned())
    {
        entity->restoreId(j["id"].get<uint32_t>());
    }

    // Transform
    if (j.contains("transform") && !j["transform"].is_object())
    {
        JsonField::warnUnusable("transform");
    }
    else if (j.contains("transform"))
    {
        const auto& t = j["transform"];
        entity->transform.position = JsonField::readVecOr(t, "position", glm::vec3(0.0f));
        entity->transform.rotation = JsonField::readVecOr(t, "rotation", glm::vec3(0.0f));
        entity->transform.scale = JsonField::readVecOr(t, "scale", glm::vec3(1.0f));
        if (t.contains("matrix"))
        {
            glm::mat4 matrix(1.0f);
            if (readMat4(t["matrix"], matrix))
            {
                entity->transform.setLocalMatrix(matrix);
            }
            else
            {
                JsonField::warn("\"matrix\" is not 16 finite numbers; it is left out");
            }
        }
    }

    // Entity state
    entity->setVisible(JsonField::readOr(j, "visible", true));
    entity->setLocked(JsonField::readOr(j, "locked", false));
    entity->setActive(JsonField::readOr(j, "active", true));

    // Components — registry-driven dispatch.
    if (j.contains("components") && !j["components"].is_object())
    {
        JsonField::warnUnusable("components");
    }
    else if (j.contains("components"))
    {
        const auto& comps = j["components"];
        const auto& registry = ComponentSerializerRegistry::instance();
        for (auto it = comps.begin(); it != comps.end(); ++it)
        {
            if (!it.value().is_object())
            {
                JsonField::warnUnusable(it.key().c_str());
                continue;
            }
            const auto* entry = registry.findByName(it.key());
            if (entry)
            {
                deserializeComponent(*entry, it.value(), *entity, resources);
            }
            else
            {
                JsonField::warn("this build has no component type '" + it.key()
                                + "'; it is left out");
            }
        }
    }

    if (references)
    {
        references->add(*entity, j);
        references->addMissingAssets(countMissingAssets(*entity));
        if (JsonField::readOr(j, "activeCamera", false))
        {
            references->noteActiveCamera(entity->getId());
        }
    }

    // Children (recursive)
    for (const auto& childJson : JsonField::arrayAt(j, "children"))
    {
        if (!deserializeEntityRecursive(childJson, scene, resources, entity, depth + 1, references))
        {
            JsonField::warn("a \"children\" entry could not be read; it is left out");
        }
    }

    return entity;
}

Entity* deserializeEntity(const json& j, Scene& scene, ResourceManager& resources)
{
    EntityReferences::Loader references;
    Entity* entity = deserializeEntity(j, scene, resources, references);
    references.resolve();
    return entity;
}

Entity* deserializeEntity(const json& j, Scene& scene, ResourceManager& resources,
                          EntityReferences::Loader& references)
{
    ensureBuiltinsRegistered();
    const JsonField::Scope scope("the file");
    Entity* entity = deserializeEntityRecursive(j, scene, resources, nullptr, /*depth=*/0, &references);
    references.addWarnings(scope.warnings());
    return entity;
}

Entity* deserializeEntityKeepingIds(const json& j, Scene& scene, ResourceManager& resources)
{
    ensureBuiltinsRegistered();
    return deserializeEntityRecursive(j, scene, resources, nullptr, /*depth=*/0,
                                      /*references=*/nullptr);
}

} // namespace EntitySerializer
} // namespace Vestige
