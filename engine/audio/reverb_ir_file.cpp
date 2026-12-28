// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_ir_file.cpp
/// @brief readReverbIr implementation.
#include "audio/reverb_ir_file.h"

#include "audio/audio_clip.h"
#include "audio/ir_level.h"
#include "audio/pcm_resample.h"

#include <cmath>

namespace Vestige
{

std::optional<ReverbIrSamples> readReverbIr(const std::string& path, std::uint32_t deviceRate)
{
    const auto clip = AudioClip::loadFromFile(path);
    if (!clip)
    {
        return std::nullopt;
    }
    ReverbIrSamples ir;
    ir.channels = clip->getChannels();
    ir.rate = deviceRate > 0 ? deviceRate : clip->getSampleRate();
    ir.floats = irAtUnitEnergy(
        resamplePcm16(clip->getSamples(), ir.channels, clip->getSampleRate(), ir.rate), ir.channels);
    if (ir.channels > 2)
    {
        ir.pcm.reserve(ir.floats.size());
        for (const float s : ir.floats)
        {
            ir.pcm.push_back(static_cast<std::int16_t>(std::lround(s * 32767.0f)));
        }
        ir.floats.clear();
    }
    return ir;
}

} // namespace Vestige
