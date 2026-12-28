// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_fog_settings.cpp
/// @brief 3D_E-1063 — scene-file fog block.
#include "editor/scene_fog_settings.h"

#include "core/logger.h"
#include "renderer/renderer.h"
#include "utils/json_number.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>

namespace Vestige
{

using json = nlohmann::json;

namespace
{

json vec3ToJson(const glm::vec3& v)
{
    return json::array({v.x, v.y, v.z});
}

float readFloat(const json& j, const char* key, float fallback, int& dropped)
{
    const auto it = j.find(key);
    if (it == j.end())
    {
        return fallback;
    }
    float value = fallback;
    if (!JsonNumber::toFloat(*it, value))
    {
        ++dropped;
    }
    return value;
}

bool readBool(const json& j, const char* key, bool fallback, int& dropped)
{
    const auto it = j.find(key);
    if (it == j.end())
    {
        return fallback;
    }
    if (!it->is_boolean())
    {
        ++dropped;
        return fallback;
    }
    return it->get<bool>();
}

glm::vec3 readVec3(const json& j, const char* key, const glm::vec3& fallback, int& dropped)
{
    const auto it = j.find(key);
    if (it == j.end())
    {
        return fallback;
    }
    if (!it->is_array() || it->size() != 3)
    {
        ++dropped;
        return fallback;
    }
    glm::vec3 out = fallback;
    for (std::size_t i = 0; i < 3; ++i)
    {
        if (!JsonNumber::toFloat((*it)[i], out[static_cast<glm::length_t>(i)]))
        {
            ++dropped;
            return fallback;
        }
    }
    return out;
}

const char* modeName(FogMode mode)
{
    switch (mode)
    {
        case FogMode::None:               return "none";
        case FogMode::Linear:             return "linear";
        case FogMode::Exponential:        return "exponential";
        case FogMode::ExponentialSquared: return "exponential_squared";
    }
    return "none";
}

FogMode modeFromName(const std::string& name, int& dropped)
{
    for (FogMode m : {FogMode::None, FogMode::Linear, FogMode::Exponential,
                      FogMode::ExponentialSquared})
    {
        if (name == modeName(m))
        {
            return m;
        }
    }
    ++dropped;
    return FogMode::None;
}

json volumeToJson(const FogVolume& v)
{
    return {
        {"shape", v.shape == FogVolumeShape::Sphere ? "sphere" : "box"},
        {"center", vec3ToJson(v.center)},
        {"half_extents", vec3ToJson(v.halfExtents)},
        {"colour", vec3ToJson(v.colour)},
        {"density", v.density},
        {"edge_softness", v.edgeSoftness},
        {"anim_speed", v.animSpeed},
    };
}

FogVolume volumeFromJson(const json& j, int& dropped)
{
    FogVolume v;
    if (j.contains("shape") && j["shape"].is_string())
    {
        v.shape = j["shape"].get<std::string>() == "sphere" ? FogVolumeShape::Sphere
                                                            : FogVolumeShape::Box;
    }
    v.center       = readVec3(j, "center", v.center, dropped);
    v.halfExtents  = readVec3(j, "half_extents", v.halfExtents, dropped);
    v.colour       = readVec3(j, "colour", v.colour, dropped);
    v.density      = std::max(0.0f, readFloat(j, "density", v.density, dropped));
    v.edgeSoftness = std::clamp(readFloat(j, "edge_softness", v.edgeSoftness, dropped), 0.0f, 1.0f);
    v.animSpeed    = readFloat(j, "anim_speed", v.animSpeed, dropped);
    return v;
}

} // namespace

FogSceneSettings captureFogSettings(const Renderer& renderer)
{
    FogSceneSettings s;
    captureFogSettings(renderer, s);
    return s;
}

void captureFogSettings(const Renderer& renderer, FogSceneSettings& out)
{
    out.mode          = renderer.getFogMode();
    out.distance      = renderer.getFogParams();
    out.heightEnabled = renderer.isHeightFogEnabled();
    out.height        = renderer.getHeightFogParams();
    out.sunEnabled    = renderer.isSunInscatterEnabled();
    out.sun           = renderer.getSunInscatterParams();
    out.volumetric    = renderer.getVolumetricFogParams();
    out.godRays       = renderer.getGodRayParams();
    out.volumes       = renderer.fogVolumes();
}

void applyFogSettings(const FogSceneSettings& settings, Renderer& renderer)
{
    renderer.setFogMode(settings.mode);
    renderer.setFogParams(settings.distance);
    renderer.setHeightFogEnabled(settings.heightEnabled);
    renderer.setHeightFogParams(settings.height);
    renderer.setSunInscatterEnabled(settings.sunEnabled);
    renderer.setSunInscatterParams(settings.sun);
    renderer.setVolumetricFogParams(settings.volumetric);
    renderer.setGodRayParams(settings.godRays);
    renderer.setFogVolumes(settings.volumes);
}

json fogSettingsToJson(const FogSceneSettings& s)
{
    json volumes = json::array();
    for (const FogVolume& v : s.volumes)
    {
        volumes.push_back(volumeToJson(v));
    }
    return {
        {"mode", modeName(s.mode)},
        {"distance", {
            {"colour", vec3ToJson(s.distance.colour)},
            {"start", s.distance.start},
            {"end", s.distance.end},
            {"density", s.distance.density},
        }},
        {"height", {
            {"enabled", s.heightEnabled},
            {"colour", vec3ToJson(s.height.colour)},
            {"fog_height", s.height.fogHeight},
            {"ground_density", s.height.groundDensity},
            {"height_falloff", s.height.heightFalloff},
            {"max_opacity", s.height.maxOpacity},
        }},
        {"sun", {
            {"enabled", s.sunEnabled},
            {"colour", vec3ToJson(s.sun.colour)},
            {"exponent", s.sun.exponent},
            {"start_distance", s.sun.startDistance},
        }},
        {"volumetric", {
            {"scattering", vec3ToJson(s.volumetric.scattering)},
            {"extinction", s.volumetric.extinction},
            {"anisotropy", s.volumetric.anisotropy},
            {"noise", {
                {"enabled", s.volumetric.noise.enabled},
                {"frequency", s.volumetric.noise.frequency},
                {"strength", s.volumetric.noise.strength},
                {"octaves", s.volumetric.noise.octaves},
                {"wind_velocity", vec3ToJson(s.volumetric.noise.windVelocity)},
            }},
        }},
        {"god_rays", {
            {"intensity", s.godRays.intensity},
            {"edge_margin", s.godRays.edgeMargin},
        }},
        {"volumes", volumes},
    };
}

int fogSettingsFromJson(const json& sceneJson, FogSceneSettings& out)
{
    out = FogSceneSettings{};
    int dropped = 0;
    const auto block = sceneJson.find("fog");
    if (block == sceneJson.end() || !block->is_object())
    {
        return 0;
    }
    const json& f = *block;

    if (f.contains("mode") && f["mode"].is_string())
    {
        out.mode = modeFromName(f["mode"].get<std::string>(), dropped);
    }

    if (f.contains("distance") && f["distance"].is_object())
    {
        const json& d = f["distance"];
        out.distance.colour  = readVec3(d, "colour", out.distance.colour, dropped);
        out.distance.start   = readFloat(d, "start", out.distance.start, dropped);
        out.distance.end     = readFloat(d, "end", out.distance.end, dropped);
        out.distance.density = std::max(0.0f, readFloat(d, "density", out.distance.density, dropped));
    }

    if (f.contains("height") && f["height"].is_object())
    {
        const json& h = f["height"];
        out.heightEnabled         = readBool(h, "enabled", out.heightEnabled, dropped);
        out.height.colour         = readVec3(h, "colour", out.height.colour, dropped);
        out.height.fogHeight      = readFloat(h, "fog_height", out.height.fogHeight, dropped);
        out.height.groundDensity  = std::max(0.0f, readFloat(h, "ground_density", out.height.groundDensity, dropped));
        out.height.heightFalloff  = std::max(0.0f, readFloat(h, "height_falloff", out.height.heightFalloff, dropped));
        out.height.maxOpacity     = std::clamp(readFloat(h, "max_opacity", out.height.maxOpacity, dropped), 0.0f, 1.0f);
    }

    // A scene saved before the sun glow was kept has no block: the glow is off.
    if (f.contains("sun") && f["sun"].is_object())
    {
        const json& s = f["sun"];
        out.sunEnabled        = readBool(s, "enabled", out.sunEnabled, dropped);
        out.sun.colour        = readVec3(s, "colour", out.sun.colour, dropped);
        out.sun.exponent      = std::max(0.0f, readFloat(s, "exponent", out.sun.exponent, dropped));
        out.sun.startDistance = std::max(0.0f, readFloat(s, "start_distance", out.sun.startDistance, dropped));
    }

    if (f.contains("volumetric") && f["volumetric"].is_object())
    {
        const json& v = f["volumetric"];
        out.volumetric.scattering = readVec3(v, "scattering", out.volumetric.scattering, dropped);
        out.volumetric.extinction = std::max(0.0f, readFloat(v, "extinction", out.volumetric.extinction, dropped));
        out.volumetric.anisotropy = std::clamp(readFloat(v, "anisotropy", out.volumetric.anisotropy, dropped), -0.99f, 0.99f);
        if (v.contains("noise") && v["noise"].is_object())
        {
            const json& n = v["noise"];
            FogNoiseParams& np = out.volumetric.noise;
            np.enabled      = readBool(n, "enabled", np.enabled, dropped);
            np.frequency    = readFloat(n, "frequency", np.frequency, dropped);
            np.strength     = std::clamp(readFloat(n, "strength", np.strength, dropped), 0.0f, 1.0f);
            const float oct = readFloat(n, "octaves", static_cast<float>(np.octaves), dropped);
            np.octaves      = static_cast<int>(std::clamp(oct, 1.0f, 5.0f));
            np.windVelocity = readVec3(n, "wind_velocity", np.windVelocity, dropped);
        }
    }

    if (f.contains("god_rays") && f["god_rays"].is_object())
    {
        const json& g = f["god_rays"];
        out.godRays.intensity  = std::max(0.0f, readFloat(g, "intensity", out.godRays.intensity, dropped));
        out.godRays.edgeMargin = std::max(0.0f, readFloat(g, "edge_margin", out.godRays.edgeMargin, dropped));
    }

    if (f.contains("volumes") && f["volumes"].is_array())
    {
        for (const json& vj : f["volumes"])
        {
            if (!vj.is_object())
            {
                ++dropped;
                continue;
            }
            if (static_cast<int>(out.volumes.size()) >= MAX_FOG_VOLUMES)
            {
                Logger::warning("Scene load: more than " + std::to_string(MAX_FOG_VOLUMES)
                                + " fog volumes; the rest are dropped");
                ++dropped;
                break;
            }
            out.volumes.push_back(volumeFromJson(vj, dropped));
        }
    }
    return dropped;
}

} // namespace Vestige
