// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_openal_convolution.cpp
/// @brief The OpenAL Soft that this project builds, with its own transform of
///        an impulse response (external/openal_fast_ir.cmake), convolves a
///        sound with the response: at the right level and the right time.
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

namespace
{

constexpr ALCint RATE = 48000;
/// AL_EFFECT_CONVOLUTION_SOFT, which the public headers do not name.
constexpr ALint EFFECT_CONVOLUTION = 0xA000;

template <typename Function>
Function alcFunction(const char* name)
{
    return reinterpret_cast<Function>(alcGetProcAddress(nullptr, name));
}

template <typename Function>
Function alFunction(const char* name)
{
    return reinterpret_cast<Function>(alGetProcAddress(name));
}

/// An OpenAL device that hands its output to the program, in one channel and
/// without the limiter. Closes with everything made in it.
class LoopbackDevice
{
public:
    LoopbackDevice()
    {
        const auto open = alcFunction<LPALCLOOPBACKOPENDEVICESOFT>("alcLoopbackOpenDeviceSOFT");
        m_device = open != nullptr ? open(nullptr) : nullptr;
        const ALCint attributes[] = {ALC_FORMAT_CHANNELS_SOFT, ALC_MONO_SOFT,
                                     ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
                                     ALC_FREQUENCY, RATE,
                                     ALC_OUTPUT_LIMITER_SOFT, ALC_FALSE, 0};
        m_context = m_device != nullptr ? alcCreateContext(m_device, attributes) : nullptr;
        alcMakeContextCurrent(m_context);
    }

    ~LoopbackDevice()
    {
        alcMakeContextCurrent(nullptr);
        if (m_context != nullptr)
        {
            alcDestroyContext(m_context);
        }
        if (m_device != nullptr)
        {
            alcCloseDevice(m_device);
        }
    }

    LoopbackDevice(const LoopbackDevice&) = delete;
    LoopbackDevice& operator=(const LoopbackDevice&) = delete;

    bool isOpen() const { return m_context != nullptr; }

    std::vector<float> render(std::size_t frames)
    {
        std::vector<float> out(frames);
        alcFunction<LPALCRENDERSAMPLESSOFT>("alcRenderSamplesSOFT")(
            m_device, out.data(), static_cast<ALCsizei>(frames));
        return out;
    }

private:
    ALCdevice* m_device = nullptr;
    ALCcontext* m_context = nullptr;
};

ALuint uploadMono(const std::vector<float>& samples)
{
    ALuint buffer = 0;
    alGenBuffers(1, &buffer);
    alBufferData(buffer, AL_FORMAT_MONO_FLOAT32, samples.data(),
                 static_cast<ALsizei>(samples.size() * sizeof(float)), RATE);
    return buffer;
}

/// Starts @a sound, heard only through the impulse response @a ir.
void playThrough(const std::vector<float>& sound, const std::vector<float>& ir)
{
    ALuint effect = 0;
    alFunction<LPALGENEFFECTS>("alGenEffects")(1, &effect);
    alFunction<LPALEFFECTI>("alEffecti")(effect, AL_EFFECT_TYPE, EFFECT_CONVOLUTION);
    ALuint slot = 0;
    alFunction<LPALGENAUXILIARYEFFECTSLOTS>("alGenAuxiliaryEffectSlots")(1, &slot);
    const auto slotSet = alFunction<LPALAUXILIARYEFFECTSLOTI>("alAuxiliaryEffectSloti");
    slotSet(slot, AL_BUFFER, static_cast<ALint>(uploadMono(ir)));
    slotSet(slot, AL_EFFECTSLOT_EFFECT, static_cast<ALint>(effect));

    ALuint silence = 0;
    alFunction<LPALGENFILTERS>("alGenFilters")(1, &silence);
    alFunction<LPALFILTERI>("alFilteri")(silence, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
    alFunction<LPALFILTERF>("alFilterf")(silence, AL_LOWPASS_GAIN, 0.0f);
    ALuint source = 0;
    alGenSources(1, &source);
    alSourcei(source, AL_BUFFER, static_cast<ALint>(uploadMono(sound)));
    alSourcei(source, AL_DIRECT_FILTER, static_cast<ALint>(silence));
    alSource3i(source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slot), 0, AL_FILTER_NULL);
    alSourcePlay(source);
}

}  // namespace

TEST(OpenAlConvolution, ASoundComesOutConvolvedWithTheImpulseResponse)
{
    LoopbackDevice device;
    ASSERT_TRUE(device.isOpen()) << "OpenAL Soft always has a loopback device";

    std::mt19937 random(7);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    // One loud echo on a tail of noise, several of OpenAL's 128-sample parts long.
    std::vector<float> ir(2000);
    for (std::size_t i = 0; i < ir.size(); ++i)
    {
        ir[i] = 0.03f * noise(random) * std::exp(-static_cast<float>(i) / 600.0f);
    }
    ir[300] += 0.5f;
    // Silence on either side: OpenAL fades a source in and out.
    constexpr std::size_t START = 4096;
    constexpr std::size_t LENGTH = 800;
    std::vector<float> sound(START + LENGTH + 4096, 0.0f);
    std::generate_n(sound.begin() + START, LENGTH, [&] { return 0.25f * noise(random); });

    playThrough(sound, ir);
    ASSERT_EQ(alGetError(), AL_NO_ERROR);
    const std::vector<float> heard = device.render(sound.size());

    std::vector<double> expected(sound.size() + ir.size(), 0.0);
    for (std::size_t i = START; i < START + LENGTH; ++i)
    {
        for (std::size_t j = 0; j < ir.size(); ++j)
        {
            expected[i + j] += static_cast<double>(sound[i]) * ir[j];
        }
    }
    double loudest = 0.0;
    double worst = 0.0;
    std::size_t worstAt = 0;
    for (std::size_t i = 0; i < heard.size(); ++i)
    {
        loudest = std::max(loudest, std::abs(expected[i]));
        const double difference = std::abs(heard[i] - expected[i]);
        if (difference > worst)
        {
            worst = difference;
            worstAt = i;
        }
    }
    ASSERT_GT(loudest, 0.05);
    EXPECT_LT(worst, 0.001 * loudest)
        << "at sample " << worstAt << ": " << heard[worstAt] << " heard, "
        << expected[worstAt] << " due";
}
