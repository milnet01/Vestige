// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_panel_undo.cpp
/// @brief 3D_E-1458 — every change made in the Audio panel counts as unsaved
///        and can be undone: add, remove, rename and value edits.
///
/// Drives the real panel headlessly. Widgets are activated by their ImGui id,
/// as keyboard navigation does.
#include "audio/acoustic_probe_component.h"
#include "audio/ambient_zone_component.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "editor/command_history.h"
#include "editor/panels/audio_panel.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <cstring>
#include <functional>
#include <string>
#include <utility>

namespace Vestige::Test
{

class AudioPanelUndoTest : public ::testing::Test
{
protected:
    Scene m_scene{"Undo"};
    CommandHistory m_history;
    AudioPanel m_panel;
    ImGuiID m_tab = 0;

    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(800.0f, 1200.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
        m_panel.setCommandHistory(&m_history);
        m_panel.setOpen(true);
    }
    void TearDown() override { ImGui::DestroyContext(); }

    void frame()
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(800.0f, 1200.0f));
        m_panel.draw(nullptr, &m_scene);
        ImGui::Render();
    }

    void openTab(const char* name)
    {
        frame();
        ImGuiTabBar* bar = GImGui->TabBars.GetByKey(
            ImGui::FindWindowByName("Audio")->GetID("AudioTabs"));
        ASSERT_NE(bar, nullptr);
        for (ImGuiTabItem& tab : bar->Tabs)
        {
            if (std::strcmp(ImGui::TabBarGetTabName(bar, &tab), name) == 0)
            {
                m_tab = tab.ID;
            }
        }
        bar->NextSelectedTabId = m_tab;
        frame();
        frame();
        ASSERT_EQ(bar->SelectedTabId, m_tab);
    }

    /// A widget of the editing block of @a list ("reverb", ...) for @a entity.
    ImGuiID inZone(const char* list, std::uint32_t entity, const char* label) const
    {
        const ImGuiID row = ImGui::GetIDWithSeed(
            static_cast<int>(entity), ImGui::GetIDWithSeed(list, nullptr, m_tab));
        return ImGui::GetIDWithSeed(label, nullptr, row);
    }
    ImGuiID inSourceRow(std::uint32_t entity, const char* label) const
    {
        return ImGui::GetIDWithSeed(
            label, nullptr, ImGui::GetIDWithSeed(static_cast<int>(entity), m_tab));
    }

    void press(ImGuiID widget)
    {
        ImGui::ActivateItemByID(widget);
        frame();
        frame();
        frame();
    }

    /// Opens @a widget for typing, types @a text a letter a frame and confirms with Enter.
    void type(ImGuiID widget, const char* text)
    {
        ImGui::ActivateItemByID(widget);
        GImGui->NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
        frame();
        ASSERT_EQ(GImGui->ActiveId, widget) << "the widget did not open for typing";
        for (const char* letter = text; *letter != '\0'; ++letter)
        {
            ImGui::GetIO().AddInputCharacter(static_cast<unsigned char>(*letter));
            frame();
        }
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        frame();
        frame();
    }

    /// One edit made one step; undo takes it back, redo repeats it.
    void expectOneStep(const std::function<bool()>& isEdited)
    {
        EXPECT_TRUE(isEdited()) << "the edit did not happen";
        EXPECT_TRUE(m_history.isDirty()) << "the edit does not count as unsaved";
        ASSERT_EQ(m_history.getCommands().size(), 1u);
        m_history.undo();
        EXPECT_FALSE(isEdited()) << "undo did not restore the scene";
        EXPECT_FALSE(m_history.isDirty());
        frame();
        frame();
        ASSERT_TRUE(m_history.canRedo()) << "drawing the panel recorded a step of its own";
        m_history.redo();
        EXPECT_TRUE(isEdited());
    }

    void forgetSteps()
    {
        m_history.clear();
        m_history.markSaved();
    }

    /// Adds an entity with the panel, then forgets that step.
    std::uint32_t added(Entity* (AudioPanel::*create)(Scene&))
    {
        const std::uint32_t id = (m_panel.*create)(m_scene)->getId();
        forgetSteps();
        return id;
    }

    template <typename Comp>
    const Comp& component(std::uint32_t entity)
    {
        return *m_scene.findEntityById(entity)->getComponent<Comp>();
    }
};

TEST_F(AudioPanelUndoTest, AddingIsAStep)
{
    using Create = Entity* (AudioPanel::*)(Scene&);
    for (const Create create : {&AudioPanel::createReverbZone, &AudioPanel::createAcousticProbe,
                                &AudioPanel::createAmbientZone, &AudioPanel::createSoundEmitter})
    {
        forgetSteps();
        const std::uint32_t id = (m_panel.*create)(m_scene)->getId();
        expectOneStep([&] { return m_scene.findEntityById(id) != nullptr; });
    }
}

TEST_F(AudioPanelUndoTest, RemovingIsAStepAndUndoBringsTheZoneBack)
{
    using Remove = bool (AudioPanel::*)(Scene&, std::uint32_t);
    const std::pair<std::uint32_t, Remove> cases[] = {
        {added(&AudioPanel::createReverbZone), &AudioPanel::removeReverbZone},
        {added(&AudioPanel::createAcousticProbe), &AudioPanel::removeAcousticProbe},
        {added(&AudioPanel::createAmbientZone), &AudioPanel::removeAmbientZone}};
    for (const auto& zone : cases)
    {
        forgetSteps();
        EXPECT_TRUE((m_panel.*zone.second)(m_scene, zone.first));
        expectOneStep([&] { return m_scene.findEntityById(zone.first) == nullptr; });
        EXPECT_FALSE((m_panel.*zone.second)(m_scene, zone.first)) << "removed twice";
    }
}

TEST_F(AudioPanelUndoTest, RenamingIsOneStepHoweverManyLetters)
{
    const std::uint32_t id = added(&AudioPanel::createReverbZone);
    openTab("Zones");
    if (HasFatalFailure()) return;
    type(inZone("reverb", id, "Name"), "Hall");
    expectOneStep([&] { return m_scene.findEntityById(id)->getName() != "Reverb Zone"; });
}

TEST_F(AudioPanelUndoTest, ZoneValuesAreSteps)
{
    const std::uint32_t reverb = added(&AudioPanel::createReverbZone);
    const std::uint32_t probe = added(&AudioPanel::createAcousticProbe);
    const std::uint32_t ambient = added(&AudioPanel::createAmbientZone);
    openTab("Zones");
    if (HasFatalFailure()) return;

    type(inZone("reverb", reverb, "Core radius"), "42");
    expectOneStep([&] { return component<ReverbZoneComponent>(reverb).coreRadius > 41.0f; });
    forgetSteps();
    type(inZone("probe", probe, "Influence radius"), "42");
    expectOneStep([&] { return component<AcousticProbeComponent>(probe).influenceRadius > 41.0f; });
    forgetSteps();
    type(inZone("ambient", ambient, "Core radius"), "42");
    expectOneStep([&] { return component<AmbientZoneComponent>(ambient).zone.coreRadius > 41.0f; });
}

// A button inside the block changes the value with nothing held afterwards.
TEST_F(AudioPanelUndoTest, AddingAClipToAZoneIsAStep)
{
    const std::uint32_t id = added(&AudioPanel::createAmbientZone);
    openTab("Zones");
    if (HasFatalFailure()) return;
    press(inZone("ambient", id, "Add one-shot clip"));
    expectOneStep([&] { return component<AmbientZoneComponent>(id).oneShotClips.size() == 1u; });
}

TEST_F(AudioPanelUndoTest, AnEmitterValueIsAStepForThatEmitterOnly)
{
    const std::uint32_t first = added(&AudioPanel::createSoundEmitter);
    const std::uint32_t second = added(&AudioPanel::createSoundEmitter);
    openTab("Sources");
    if (HasFatalFailure()) return;
    type(inSourceRow(first, "Pitch"), "2");
    expectOneStep([&] { return component<AudioSourceComponent>(first).pitch > 1.9f; });
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(second).pitch, 1.0f);
}

TEST_F(AudioPanelUndoTest, TypedEmitterValuesStayInsideTheirLimits_1773)
{
    const std::uint32_t id = added(&AudioPanel::createSoundEmitter);
    openTab("Sources");
    if (HasFatalFailure()) return;
    type(inSourceRow(id, "Volume"), "5");
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(id).volume, 1.0f);
    type(inSourceRow(id, "Min distance"), "-3");
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(id).minDistance, 0.0f);
}

TEST_F(AudioPanelUndoTest, ALongHearingDistanceIsNotCut_1773)
{
    const std::uint32_t id = added(&AudioPanel::createSoundEmitter);
    openTab("Sources");
    if (HasFatalFailure()) return;
    type(inSourceRow(id, "Max distance"), "8000");
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(id).maxDistance, 8000.0f);
    type(inSourceRow(id, "Max distance"), "9000000");
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(id).maxDistance, 1.0e6f);

    // From a scene file, which has no limit: opened and confirmed as it is.
    m_scene.findEntityById(id)->getComponent<AudioSourceComponent>()->maxDistance = 3.0e6f;
    type(inSourceRow(id, "Max distance"), "3000000");
    EXPECT_FLOAT_EQ(component<AudioSourceComponent>(id).maxDistance, 3.0e6f);
}

} // namespace Vestige::Test
