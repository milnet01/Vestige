// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_captions_no_device.cpp
/// @brief 3D_E-1467: with no working sound device every scene sound still
///        shows its caption, once.
#include "audio/ambient_zone_component.h"
#include "audio/audio_engine.h"
#include "audio/audio_source_component.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "scripting/action_nodes.h"
#include "scripting/node_type_registry.h"
#include "scripting/script_context.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "systems/ambient_system.h"
#include "systems/audio_system.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace Vestige;

namespace
{

constexpr float kFrame = 1.0f / 60.0f;

/// A bare engine whose AudioSystem runs without a device, and the captions
/// it announced.
class NoDeviceCaptions : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_audio = m_engine.getSystemRegistry().registerSystem<AudioSystem>();
#ifndef _WIN32
        TestAudio::withNullAudioDriver([this] { return m_audio->initialize(m_engine); });
#else
        m_audio->initialize(m_engine);
#endif
        // Taken away again: what is left is what a failed open leaves.
        m_audio->getAudioEngine().shutdown();
        ASSERT_FALSE(m_audio->isAvailable());
        m_audio->getAudioEngine().setCaptionAnnouncer(
            [this](const std::string& clip) { m_captions.push_back(clip); });
        m_engine.getSceneManager().createScene("silent");
        m_engine.getSceneManager().setActiveScene("silent");
        m_scene = m_engine.getSceneManager().getActiveScene();
    }

    void TearDown() override { m_audio->shutdown(); }

    Engine m_engine;
    AudioSystem* m_audio = nullptr;
    Scene* m_scene = nullptr;
    std::vector<std::string> m_captions;
};

using Captions = std::vector<std::string>;

}  // namespace

TEST_F(NoDeviceCaptions, AnAutoPlaySourceShowsItsCaptionOnce)
{
    for (const bool spatial : {true, false})
    {
        auto* source = m_scene->createEntity(spatial ? "spatial" : "flat")
            ->addComponent<AudioSourceComponent>();
        source->clipPath = spatial ? "voice.wav" : "radio.wav";
        source->spatial = spatial;
        source->autoPlay = true;
    }
    for (int i = 0; i < 1200; ++i) m_audio->update(kFrame);
    EXPECT_EQ(m_captions, (Captions{"voice.wav", "radio.wav"}));
}

TEST_F(NoDeviceCaptions, NothingIsCaptionedWhileEditing)
{
    auto* source = m_scene->createEntity("source")->addComponent<AudioSourceComponent>();
    source->clipPath = "voice.wav";
    source->autoPlay = true;
    m_engine.getEventBus().publish(ScenePlaybackChangedEvent(false));
    for (int i = 0; i < 300; ++i) m_audio->update(kFrame);
    EXPECT_TRUE(m_captions.empty());
}

TEST_F(NoDeviceCaptions, AnAmbientBedShowsItsCaptionOnce)
{
    AmbientSystem ambient;
    ambient.initialize(m_engine);
    Entity* zone = m_scene->createEntity("zone");
    zone->transform.position = m_engine.getCamera().getPosition();
    zone->addComponent<AmbientZoneComponent>()->zone.clipPath = "wind.wav";
    zone->update(0.0f);
    for (int i = 0; i < 1200; ++i) ambient.update(kFrame);
    EXPECT_EQ(m_captions, Captions{"wind.wav"});
    ambient.shutdown();
}

TEST_F(NoDeviceCaptions, ThePlaySoundNodeShowsItsCaption)
{
    NodeTypeRegistry nodes;
    registerActionNodeTypes(nodes);
    ScriptGraph graph;
    const uint32_t id = graph.addNode("PlaySound");
    graph.findNode(id)->properties["clipPath"] = ScriptValue(std::string("bell.wav"));
    ScriptInstance instance;
    instance.initialize(graph, 1);
    ScriptContext context(instance, nodes, &m_engine);
    context.executeNode(id);
    EXPECT_EQ(m_captions, Captions{"bell.wav"});
}

TEST_F(NoDeviceCaptions, AnAudioPlayEventPlaysItsSound_1362)
{
    m_engine.getEventBus().publish(AudioPlayEvent("gong.wav", glm::vec3(0.0f)));
    EXPECT_EQ(m_captions, Captions{"gong.wav"});
}
