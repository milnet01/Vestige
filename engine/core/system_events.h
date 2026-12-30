// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file system_events.h
/// @brief Typed event structs for cross-system communication via EventBus.
///
/// Rule: events are for discrete occurrences. For continuous position-dependent
/// data (wind, temperature, etc.), systems query EnvironmentForces directly.
#pragma once

#include "core/event.h"
#include "core/mind_ref.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace Vestige
{

class Scene;

/// @brief Fired after a scene has finished loading and is ready for use.
struct SceneLoadedEvent : public Event
{
    Scene* scene;

    explicit SceneLoadedEvent(Scene* s) : scene(s) {}
};

/// @brief Fired when the scene starts or stops running (the editor's PLAY and
///        EDIT modes). Audio runs only while `playing`.
struct ScenePlaybackChangedEvent : public Event
{
    bool playing;

    explicit ScenePlaybackChangedEvent(bool p) : playing(p) {}
};

/// @brief Fired before a scene is about to be unloaded.
struct SceneUnloadedEvent : public Event
{
    Scene* scene;
    /// True when the same scene's contents are about to be put back (leaving
    /// Play, 3D_E-1367): what lives outside the entities stays.
    bool restoring = false;

    explicit SceneUnloadedEvent(Scene* s, bool isRestoring = false)
        : scene(s), restoring(isRestoring) {}
};

/// @brief Fired when the active UI language changes (Phase 10 Localization L4).
/// String consumers (UILabel, world labels, plaques, subtitles, toasts) that
/// cached a tr() result subscribe to this and re-fetch their strings on
/// receipt. Published synchronously inside LocalizationService::setLanguage().
struct LanguageChangedEvent : public Event
{
    std::string languageCode; ///< BCP 47 short tag now active ("en"/"he"/...).

    explicit LanguageChangedEvent(const std::string& code) : languageCode(code) {}
};

/// @brief Fired by AtmosphereSystem in a frame that finds one of these values
/// changed since the last event. The wind is the base strength in m/s; gusts
/// and a change of direction alone fire nothing.
struct WeatherChangedEvent : public Event
{
    float temperature;
    float humidity;
    float precipitation;
    float windStrength;

    WeatherChangedEvent(float temp, float hum, float precip, float wind)
        : temperature(temp), humidity(hum), precipitation(precip), windStrength(wind)
    {
    }
};

/// @brief Fired when the active scene is about to remove an entity: once for it
/// and once for each descendant, while all of them are still in the scene.
/// Entities a listener adds or removes are dealt with when the scene's next
/// update ends. An editor delete that undo can take back is not announced, nor
/// is each entity of a scene being emptied: see SceneUnloadedEvent.
struct EntityDestroyedEvent : public Event
{
    uint32_t entityId;

    explicit EntityDestroyedEvent(uint32_t id) : entityId(id) {}
};

/// @brief Fired by TerrainSystem in a frame that finds terrain heights changed
/// (sculpt, undo, a new or loaded terrain). Holds one world rectangle, in
/// metres, around all the changes since the last event. Painting fires nothing.
struct TerrainModifiedEvent : public Event
{
    float minX;
    float minZ;
    float maxX;
    float maxZ;

    TerrainModifiedEvent(float x0, float z0, float x1, float z1)
        : minX(x0), minZ(z0), maxX(x1), maxZ(z1)
    {
    }
};

/// @brief Fired when an animated entity's clip passes one of its events, such as
///        a foot touching the ground. A looping clip fires each event once a round;
///        a jump to another time fires none.
struct AnimationClipEvent : public Event
{
    std::uint32_t entityId = 0;
    std::string_view name;   ///< Left and right swapped when the clip plays mirrored.
                             ///< Valid only during the call, like @a value.
    std::string_view value;  ///< Free text from the clip.
    glm::vec3 position{0.0f};  ///< The entity's place in the world.
    float speed = 0.0f;  ///< How fast the entity moves, or its clip would carry it (m/s).
};

/// @brief Fired when somebody has done a deed that people nearby may notice, such as
///        knocking a stall over. MindSystem listens.
struct DeedEvent : public Event
{
    std::string deed;  ///< A name from people.json.
    std::uint32_t doer = MindRef::NOBODY;
    std::uint32_t whom = MindRef::NOBODY;  ///< The thing or person it was done to.
    glm::vec3 position{0.0f};
};

/// @brief A request for a one-shot sound effect at a position. AudioSystem
/// plays it at once.
struct AudioPlayEvent : public Event
{
    std::string clipPath;
    glm::vec3 position;
    float volume;

    AudioPlayEvent(const std::string& path, const glm::vec3& pos, float vol = 1.0f)
        : clipPath(path), position(pos), volume(vol)
    {
    }
};

/// @brief Fired when a navmesh has been baked from scene geometry.
struct NavMeshBakedEvent : public Event
{
    int polyCount;
    float bakeTimeMs;

    NavMeshBakedEvent(int polys, float ms) : polyCount(polys), bakeTimeMs(ms) {}
};

} // namespace Vestige
