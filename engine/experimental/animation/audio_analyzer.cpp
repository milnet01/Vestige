// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_analyzer.cpp
/// @brief Real-time audio analysis for amplitude-based lip sync.
///
/// Uses RMS energy, and for spectral analysis the shared radix-2 `computeFFT`
/// in audio/audio_spectrum.h.
#include "experimental/animation/audio_analyzer.h"

#include "audio/audio_spectrum.h"  // shared radix-2 computeFFT (extracted, AX12)

#include <algorithm>
#include <cmath>

namespace Vestige
{

// π as a portable constant. <cmath>'s M_PI is not standard C++ and is absent
// on MSVC unless _USE_MATH_DEFINES is set before the (possibly transitive)
// <cmath> include; a local constexpr avoids that fragility (C++17, no std::numbers).
static constexpr double kPi = 3.14159265358979323846;

AudioAnalyzer::AudioAnalyzer()
    : m_fftReal(FFT_SIZE)
    , m_fftImag(FFT_SIZE)
{
    // Hann window, to reduce spectral leakage.
    for (size_t i = 0; i < FFT_SIZE; ++i)
    {
        m_window[i] = 0.5f * (1.0f - std::cos(2.0f * static_cast<float>(kPi) *
                      static_cast<float>(i) / static_cast<float>(FFT_SIZE - 1)));
    }
}

void AudioAnalyzer::feedSamples(const float* samples, size_t count, int sampleRate)
{
    if (samples == nullptr || count == 0)
    {
        return;
    }

    // --- RMS energy (time-domain) ---
    float sumSquares = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        sumSquares += samples[i] * samples[i];
    }
    m_rms = std::sqrt(sumSquares / static_cast<float>(count));

    // Apply silence threshold
    if (m_rms < m_silenceThreshold)
    {
        m_rms = 0.0f;
    }

    // --- FFT for spectral centroid (if we have enough samples) ---
    if (count >= FFT_SIZE)
    {
        m_hasSpectralData = true;

        // A silent block has no brightness worth measuring: skip the FFT.
        if (m_rms == 0.0f)
        {
            m_spectralCentroid = 0.0f;
            return;
        }

        // Use the last FFT_SIZE samples
        const float* fftStart = samples + (count - FFT_SIZE);
        std::vector<float>& real = m_fftReal;
        std::vector<float>& imag = m_fftImag;
        for (size_t i = 0; i < FFT_SIZE; ++i)
        {
            real[i] = fftStart[i] * m_window[i];
            imag[i] = 0.0f;
        }

        computeFFT(real, imag);

        // Compute spectral centroid from magnitude spectrum
        // Only use first half (Nyquist)
        float weightedSum = 0.0f;
        float magnitudeSum = 0.0f;
        size_t halfSize = FFT_SIZE / 2;

        for (size_t i = 1; i < halfSize; ++i)  // Skip DC bin
        {
            float magnitude = std::sqrt(real[i] * real[i] + imag[i] * imag[i]);
            float frequency = static_cast<float>(i) * static_cast<float>(sampleRate) /
                              static_cast<float>(FFT_SIZE);
            weightedSum += frequency * magnitude;
            magnitudeSum += magnitude;
        }

        if (magnitudeSum > 1e-6f)
        {
            float centroidHz = weightedSum / magnitudeSum;
            // Normalize to [0, 1] range. Speech typically 100-4000 Hz.
            // Map: 100 Hz -> 0.0, 4000 Hz -> 1.0
            // TODO: revisit via Formula Workbench (hand-picked 100-4000 Hz range).
            m_spectralCentroid = std::clamp((centroidHz - 100.0f) / 3900.0f, 0.0f, 1.0f);
        }
        else
        {
            m_spectralCentroid = 0.0f;
        }
    }
    else
    {
        m_hasSpectralData = false;
    }
}

float AudioAnalyzer::getRMS() const
{
    return m_rms;
}

float AudioAnalyzer::getSpectralCentroid() const
{
    return m_spectralCentroid;
}

Viseme AudioAnalyzer::getEstimatedViseme() const
{
    // Silent
    if (m_rms < 1e-4f)
    {
        return Viseme::X;
    }

    // TODO: revisit via Formula Workbench — every RMS and centroid cut-off
    // below is hand-tuned, with no fitted reference data.

    // Without spectral data, use RMS-only estimation
    if (!m_hasSpectralData)
    {
        // Simple volume-to-jaw mapping
        if (m_rms < 0.05f) return Viseme::B;   // Barely audible → teeth
        if (m_rms < 0.15f) return Viseme::C;   // Moderate → open
        return Viseme::D;                       // Loud → wide open
    }

    // With spectral data: RMS + centroid for better estimation
    //
    // High centroid (bright) = sibilants, consonants → B (teeth)
    // Low centroid + low volume = soft vowel → E (rounded)
    // Low centroid + high volume = open vowel → D (wide)
    // Mid centroid + mid volume = neutral → C (open)

    if (m_spectralCentroid > 0.6f)
    {
        // Bright sounds: sibilants (S, T, K) or F/V
        return (m_rms > 0.1f) ? Viseme::G : Viseme::B;
    }
    else if (m_spectralCentroid < 0.25f)
    {
        // Dark sounds: nasal (M, N) or rounded vowels
        if (m_rms < 0.08f) return Viseme::A;  // Quiet + dark = bilabial
        if (m_rms < 0.2f)  return Viseme::E;  // Moderate + dark = rounded
        return Viseme::D;                       // Loud + dark = wide open
    }
    else
    {
        // Mid-range: typical vowels
        if (m_rms < 0.1f)  return Viseme::C;  // Moderate → open
        if (m_rms < 0.25f) return Viseme::C;  // Standard open mouth
        return Viseme::D;                       // Loud → wide
    }
}

float AudioAnalyzer::getJawOpenWeight() const
{
    // TODO: revisit via Formula Workbench (hand-picked 0.3 RMS full-open level).
    // Smoothstep from silence threshold to 0.3 RMS. A threshold at or above
    // 0.3 leaves no ramp to divide by: the jaw is then shut up to the
    // threshold and open above it.
    const float ramp = 0.3f - m_silenceThreshold;
    if (ramp <= 0.0f)
    {
        return (m_rms > m_silenceThreshold) ? 1.0f : 0.0f;
    }
    float t = std::clamp((m_rms - m_silenceThreshold) / ramp, 0.0f, 1.0f);
    // Smoothstep: 3t^2 - 2t^3
    return t * t * (3.0f - 2.0f * t);
}

bool AudioAnalyzer::hasSpectralData() const
{
    return m_hasSpectralData;
}

void AudioAnalyzer::setSilenceThreshold(float threshold)
{
    m_silenceThreshold = std::max(0.0f, threshold);
}

float AudioAnalyzer::getSilenceThreshold() const
{
    return m_silenceThreshold;
}

void AudioAnalyzer::reset()
{
    m_rms = 0.0f;
    m_spectralCentroid = 0.0f;
    m_hasSpectralData = false;
}

} // namespace Vestige
