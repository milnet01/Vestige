// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_device_question.cpp
/// @brief 3D_E-1465: a change of sound device asks the user, in the editor's
///        dialog among other places, and a yes moves sound to the driver's
///        default device. No device is opened: the reopen call is replaced.
#include "audio/audio_device_question.h"
#include "audio/audio_engine.h"
#include "audio_device_helpers.h"
#include "core/engine.h"
#include "core/job_system.h"
#include "editor/panels/audio_device_dialog.h"
#include "input/input_bindings.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace Vestige;

namespace
{

/// An engine whose reopen call only counts, and the question attached to it.
struct Rig
{
    AudioEngine engine;
    AudioDeviceQuestion question;
    std::vector<AudioDeviceNotice> shown;
    int reopens = 0;
    bool named = false;
    bool reopenWorks = true;

    Rig()
    {
        engine.setDeviceReopenCall([this](const char* name)
        {
            ++reopens;
            named = named || name != nullptr;
            return reopenWorks;
        });
        question.attach(engine, [this](AudioDeviceNotice notice) { shown.push_back(notice); });
    }

    /// Longer than the notice of a switch is up before the switch.
    void wait()
    {
        for (int i = 0; i < 60; ++i) question.update(1.0f / 60.0f);
    }

    void changeDevice()
    {
        engine.onDeviceChanged();
        engine.pollAndHandleDeviceChange();
    }
};

}  // namespace

TEST(AudioDeviceQuestion, AChangeAsksAndYesMovesSoundToTheDefaultDevice)
{
    Rig rig;
    rig.changeDevice();
    ASSERT_TRUE(rig.question.isAsking());
    EXPECT_EQ(rig.shown, std::vector<AudioDeviceNotice>{AudioDeviceNotice::AskNewDefault});
    EXPECT_EQ(rig.reopens, 0) << "nothing may happen before the answer";

    rig.question.answer(true);
    EXPECT_EQ(rig.shown.back(), AudioDeviceNotice::Switching);
    rig.question.update(1.0f / 60.0f);
    EXPECT_EQ(rig.reopens, 0) << "the picture may stop before the notice is seen";
    rig.wait();
    EXPECT_EQ(rig.reopens, 1);
    EXPECT_EQ(rig.shown.back(), AudioDeviceNotice::Switched);
    EXPECT_FALSE(rig.named) << "the event's message is not a device name";
    EXPECT_FALSE(rig.question.isAsking());
    rig.question.answer(true);  // answered already
    rig.wait();
    EXPECT_EQ(rig.reopens, 1);
}

TEST(AudioDeviceQuestion, NoLeavesTheDeviceAlone)
{
    Rig rig;
    rig.changeDevice();
    rig.question.answer(false);
    rig.wait();
    EXPECT_EQ(rig.reopens, 0);
    EXPECT_FALSE(rig.question.isAsking());
}

TEST(AudioDeviceQuestion, AYesThatFailsAsksAgain)
{
    Rig rig;
    rig.reopenWorks = false;
    rig.changeDevice();
    rig.question.answer(true);
    rig.wait();
    EXPECT_TRUE(rig.question.isAsking());
    EXPECT_TRUE(rig.question.lastTryFailed());
    EXPECT_EQ(rig.shown.back(), AudioDeviceNotice::AskNewDefault);
    rig.reopenWorks = true;
    rig.question.answer(true);
    rig.wait();
    EXPECT_EQ(rig.reopens, 2);
    EXPECT_FALSE(rig.question.isAsking());
}

#ifndef _WIN32
// A second open would stop the picture until the engine's own try is over.
TEST(AudioDeviceQuestion, AMoveWaitsForTheEnginesOwnTryAndTakesItsAnswer)
{
    std::atomic<bool> release{false};
    JobSystem jobs(JobSystemConfig{1});
    Rig rig;
    rig.reopenWorks = false;
    rig.engine.setDeviceHotSwapMode(DeviceHotSwapMode::Auto);
    if (!TestAudio::openNullAudioDevice(rig.engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    std::chrono::steady_clock::time_point now{};
    rig.engine.setRetryClock([&now] { return now; });
    rig.engine.setDeviceConnectedQuery([&rig] { return rig.reopenWorks; });
    rig.engine.setDeviceProbeCall([&release]
    {
        for (int ms = 0; ms < 5000 && !release.load(); ++ms)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    });
    const auto waitUntilRunningIs = [&rig](bool running)
    {
        for (int ms = 0; ms < 5000 && rig.engine.isDeviceProbeRunning() != running; ++ms)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    };
    rig.engine.pollAndHandleDeviceChange(&jobs);
    now += std::chrono::seconds(2);
    rig.engine.pollAndHandleDeviceChange(&jobs);
    waitUntilRunningIs(true);
    ASSERT_TRUE(rig.engine.isDeviceProbeRunning());
    ASSERT_EQ(rig.reopens, 1);  // the try at the loss itself

    rig.question.switchToDefault();
    rig.wait();
    EXPECT_EQ(rig.reopens, 1) << "opened a device while a worker was opening one";
    EXPECT_TRUE(rig.question.isSwitching());

    rig.reopenWorks = true;
    release.store(true);
    waitUntilRunningIs(false);
    EXPECT_TRUE(rig.engine.pollAndHandleDeviceChange(&jobs));
    rig.wait();
    EXPECT_EQ(rig.shown.back(), AudioDeviceNotice::Switched);
    EXPECT_EQ(rig.reopens, 2) << "opened again though sound was back";
}
#endif

// 3D_E-1793: when the sound server restarts nothing may ask, and the key was
// dead then.
TEST(AudioDeviceQuestion, SoundCanBeMovedWithoutBeingAsked)
{
    Rig rig;
    ASSERT_FALSE(rig.question.isAsking());
    rig.question.switchToDefault();
    rig.question.switchToDefault();  // pressed twice
    rig.wait();
    EXPECT_EQ(rig.reopens, 1);
    EXPECT_FALSE(rig.question.isAsking());

    rig.reopenWorks = false;
    rig.question.switchToDefault();
    rig.wait();
    EXPECT_TRUE(rig.question.isAsking()) << "the user is told that it did not work";
    EXPECT_TRUE(rig.question.lastTryFailed());

    rig.reopenWorks = true;
    rig.question.switchToDefault();
    rig.wait();
    EXPECT_FALSE(rig.question.isAsking()) << "it settles the question";
}

TEST(AudioDeviceQuestion, WithNoDeviceItSaysSo)
{
    AudioEngine silent;  // found no device at start-up
    AudioDeviceQuestion question;
    std::vector<AudioDeviceNotice> shown;
    question.attach(silent, [&shown](AudioDeviceNotice notice) { shown.push_back(notice); });
    question.switchToDefault();
    for (int i = 0; i < 60; ++i) question.update(1.0f / 60.0f);
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown.back(), AudioDeviceNotice::NoDevice);
    EXPECT_FALSE(question.isAsking()) << "there is nothing to answer";
}

#ifndef _WIN32
TEST(AudioDeviceQuestion, NothingIsDoneWhileSoundPlaysOnTheDefaultDevice)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine)) GTEST_SKIP() << "no OpenAL device could be opened";
    int reopens = 0;
    engine.setDeviceReopenCall([&reopens](const char*) { ++reopens; return true; });
    AudioDeviceQuestion question;
    std::vector<AudioDeviceNotice> shown;
    question.attach(engine, [&shown](AudioDeviceNotice notice) { shown.push_back(notice); });
    engine.pollAndHandleDeviceChange();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    engine.pollAndHandleDeviceChange();

    question.switchToDefault();
    for (int i = 0; i < 60; ++i) question.update(1.0f / 60.0f);
    EXPECT_EQ(reopens, 0) << "the picture stops for nothing";
    EXPECT_EQ(shown, std::vector<AudioDeviceNotice>{AudioDeviceNotice::AlreadyCurrent});

    // A device that is gone is not good enough, whatever its name.
    engine.setDeviceConnectedQuery([] { return false; });
    question.switchToDefault();
    for (int i = 0; i < 60; ++i) question.update(1.0f / 60.0f);
    EXPECT_EQ(reopens, 1);
    engine.shutdown();
}
#endif

TEST(AudioDeviceQuestion, ALostDeviceStaysTheSubject)
{
    Rig rig;
    rig.question.ask(AudioDeviceChange::Lost);
    rig.question.ask(AudioDeviceChange::NewDefault);
    EXPECT_EQ(rig.question.change(), AudioDeviceChange::Lost);
}

TEST(AudioDeviceQuestion, PoliciesOffAndAutoNeverAsk)
{
    for (const auto mode : {DeviceHotSwapMode::Off, DeviceHotSwapMode::Auto})
    {
        Rig rig;
        rig.engine.setDeviceHotSwapMode(mode);
        rig.changeDevice();
        EXPECT_FALSE(rig.question.isAsking());
        EXPECT_EQ(rig.reopens, mode == DeviceHotSwapMode::Auto ? 1 : 0);
        EXPECT_FALSE(rig.named) << "the event's message is not a device name";
    }
}

// --- The editor's dialog -----------------------------------------------------

class AudioDeviceDialogTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(800.0f, 600.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
        m_dialog.setQuestion(&m_rig.question);
    }

    void TearDown() override { ImGui::DestroyContext(); }

    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            ImGui::NewFrame();
            m_dialog.draw();
            m_rig.question.update(1.0f / 60.0f);
            m_open = ImGui::IsPopupOpen(AudioDeviceDialog::TITLE);
            ImGui::Render();
        }
    }

    /// Clicks the dialog's Yes or No, wherever its row put it.
    void click(const char* button)
    {
        frames(3);  // the dialog fits itself to its text a frame late
        ImGuiWindow* window = ImGui::FindWindowByName(AudioDeviceDialog::TITLE);
        ASSERT_NE(window, nullptr);
        const ImGuiID id = window->GetID(button);
        const ImRect inside = window->InnerRect;
        for (float y = inside.Min.y; y < inside.Max.y; y += 4.0f)
        {
            for (float x = inside.Min.x; x < inside.Max.x; x += 8.0f)
            {
                ImGui::GetIO().AddMousePosEvent(x, y);
                frames(1);
                if (GImGui->HoveredId != id) continue;
                ImGui::GetIO().AddMouseButtonEvent(0, true);
                frames(1);
                ImGui::GetIO().AddMouseButtonEvent(0, false);
                frames(2);
                return;
            }
        }
        FAIL() << "no button " << button;
    }

    Rig m_rig;
    AudioDeviceDialog m_dialog;
    bool m_open = false;
};

TEST_F(AudioDeviceDialogTest, ItOpensOnAChangeAndYesSwitches)
{
    frames(3);
    EXPECT_FALSE(m_open);
    m_rig.changeDevice();
    frames(3);
    ASSERT_TRUE(m_open) << "nothing on the screen asks";
    click(AudioDeviceDialog::YES);
    EXPECT_TRUE(m_open) << "it says to wait";
    frames(60);
    EXPECT_EQ(m_rig.reopens, 1);
    EXPECT_FALSE(m_open);
}

TEST_F(AudioDeviceDialogTest, NoClosesItAndAYesThatFailedKeepsItUp)
{
    m_rig.reopenWorks = false;
    m_rig.changeDevice();
    frames(3);
    click(AudioDeviceDialog::YES);
    frames(60);
    EXPECT_TRUE(m_open);
    click(AudioDeviceDialog::NO);
    EXPECT_FALSE(m_open);
    EXPECT_EQ(m_rig.reopens, 1);
    EXPECT_FALSE(m_rig.question.isAsking());
}
