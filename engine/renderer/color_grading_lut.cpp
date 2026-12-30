// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file color_grading_lut.cpp
/// @brief 3D LUT management for color grading post-processing.
#include "renderer/color_grading_lut.h"
#include "renderer/color_grading_presets.h"
#include "utils/cube_loader.h"
#include "utils/load_guard.h"
#include "core/logger.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace Vestige
{

static const int LUT_SIZE = 32;

ColorGradingLut::ColorGradingLut() = default;

ColorGradingLut::~ColorGradingLut()
{
    for (auto& preset : m_presets)
    {
        if (preset.textureId != 0)
        {
            glDeleteTextures(1, &preset.textureId);
        }
    }
}

ColorGradingLut::ColorGradingLut(ColorGradingLut&& other) noexcept
    : m_presets(std::move(other.m_presets))
    , m_look(std::move(other.m_look))
    , m_intensity(other.m_intensity)
{
    other.m_look = ColorLookState{};
    other.m_intensity = 1.0f;
}

ColorGradingLut& ColorGradingLut::operator=(ColorGradingLut&& other) noexcept
{
    if (this != &other)
    {
        // Destroy own GPU resources
        for (auto& preset : m_presets)
        {
            if (preset.textureId != 0)
            {
                glDeleteTextures(1, &preset.textureId);
            }
        }

        // Transfer all state
        m_presets = std::move(other.m_presets);
        m_look = std::move(other.m_look);
        m_intensity = other.m_intensity;

        // Zero the source
        other.m_look = ColorLookState{};
        other.m_intensity = 1.0f;
    }
    return *this;
}

void ColorGradingLut::initialize()
{
    // Preset 0: Neutral (identity)
    addGeneratedPreset("Neutral", LUT_SIZE, [](const glm::vec3& c)
    {
        return c;
    });

    // Presets 1–4: per-pixel transforms live in color_grading_presets.h
    // so the unit tests in tests/test_color_grading.cpp drive the same
    // production functions instead of re-implementing the formulas.
    addGeneratedPreset("Warm Golden",   LUT_SIZE, ColorGradingPresets::warmGolden);
    addGeneratedPreset("Cool Blue",     LUT_SIZE, ColorGradingPresets::coolBlue);
    addGeneratedPreset("High Contrast", LUT_SIZE, ColorGradingPresets::highContrast);
    addGeneratedPreset("Desaturated",   LUT_SIZE, ColorGradingPresets::desaturated);

    Logger::info("Color grading: " + std::to_string(m_presets.size()) + " LUT presets loaded");
}

std::string colorGradeLoadMessage(ColorGradeLoad result, const std::string& name)
{
    switch (result)
    {
        case ColorGradeLoad::LOADED:
            return "Loaded and in use: " + name;
        case ColorGradeLoad::LOADED_OTHER_RANGE:
            return "Loaded and in use: " + name
                + "\nIts colours will be off: the file's input range is not 0 to 1.";
        case ColorGradeLoad::FAILED:
            break;
    }
    return "Not loaded. The console says why.";
}

ColorGradeLoad ColorGradingLut::loadCubeFile(const std::string& filePath, const std::string& name,
                                             CubeFileSource source)
{
    // What the guard returns for a refused file.
    static_assert(ColorGradeLoad{} == ColorGradeLoad::FAILED);
    return loadOrRefuse("Colour look", filePath,
                        [&] { return readCubeFile(filePath, name, source); });
}

ColorGradeLoad ColorGradingLut::readCubeFile(const std::string& filePath, const std::string& name,
                                             CubeFileSource source)
{
    CubeData data = CubeLoader::load(filePath, source);
    if (data.size == 0)
    {
        return ColorGradeLoad::FAILED;
    }

    LutPreset preset;
    // One form for one file, however the path to it was written.
    std::error_code error;
    preset.file = std::filesystem::weakly_canonical(filePath, error);
    if (error)
    {
        preset.file = filePath;
    }
    preset.namedFile = std::filesystem::absolute(filePath, error).lexically_normal();
    if (error)
    {
        preset.namedFile = filePath;
    }
    preset.name = name.empty() ? (data.title.empty() ? filePath : data.title) : name;
    preset.size = data.size;
    // All that may run out of memory comes before the texture, which nothing
    // would free.
    ColorLookState look{0, m_look.isOn, preset.namedFile, false};
    const std::string message = "Color grading: loaded external LUT '" + preset.name + "'";
    m_presets.reserve(m_presets.size() + 1);

    preset.textureId = createTexture3D(data.rgbaData, data.size);
    if (preset.textureId == 0)
    {
        return ColorGradeLoad::FAILED;
    }
    const auto place = std::find_if(m_presets.begin(), m_presets.end(),
        [&preset](const LutPreset& other) { return other.file == preset.file; });
    look.preset = static_cast<int>(place - m_presets.begin());
    if (place == m_presets.end())
    {
        m_presets.push_back(std::move(preset));
    }
    else
    {
        glDeleteTextures(1, &place->textureId);
        *place = std::move(preset);
    }
    m_look = std::move(look);

    Logger::info(message);
    return data.hasOtherInputRange ? ColorGradeLoad::LOADED_OTHER_RANGE : ColorGradeLoad::LOADED;
}

void ColorGradingLut::bind(unsigned int unit) const
{
    if (m_presets.empty())
    {
        return;
    }

    glBindTextureUnit(unit, m_presets[static_cast<size_t>(m_look.preset)].textureId);
}

void ColorGradingLut::nextPreset()
{
    if (m_presets.empty())
    {
        return;
    }
    const int next = (m_look.isOn ? m_look.preset : 0) + 1;
    select(next % static_cast<int>(m_presets.size()));
    m_look.isOn = m_look.preset != 0;
}

void ColorGradingLut::select(int index)
{
    m_look.preset = index;
    m_look.isUnreadInUse = false;
    const std::filesystem::path& file = m_presets[static_cast<size_t>(index)].namedFile;
    if (!file.empty())
    {
        m_look.sceneFile = file;
    }
}

bool ColorGradingLut::isSceneLookInUse() const
{
    if (m_look.isUnreadInUse)
    {
        return true;
    }
    return m_look.isOn && !m_look.sceneFile.empty() && !m_presets.empty()
        && m_presets[static_cast<size_t>(m_look.preset)].namedFile == m_look.sceneFile;
}

void ColorGradingLut::forgetLoadedLooks()
{
    m_look.sceneFile.clear();
    m_look.isUnreadInUse = false;
    // The built-in looks come first, so theirs keep their places.
    const auto firstLoaded = std::find_if(m_presets.begin(), m_presets.end(),
        [](const LutPreset& preset) { return !preset.file.empty(); });
    if (m_look.preset >= static_cast<int>(firstLoaded - m_presets.begin()))
    {
        m_look.preset = 0;
        m_look.isOn = false;
    }
    for (auto preset = firstLoaded; preset != m_presets.end(); ++preset)
    {
        glDeleteTextures(1, &preset->textureId);
    }
    m_presets.erase(firstLoaded, m_presets.end());
}

void ColorGradingLut::setUnreadSceneLook(const std::filesystem::path& file, bool isInUse)
{
    m_look = ColorLookState{0, false, file, isInUse};
}

void ColorGradingLut::restoreState(const ColorLookState& state)
{
    if (state.preset < static_cast<int>(m_presets.size()))
    {
        m_look = state;
    }
}

std::string ColorGradingLut::getCurrentPresetName() const
{
    if (m_presets.empty())
    {
        return "None";
    }
    return m_presets[static_cast<size_t>(m_look.preset)].name;
}

int ColorGradingLut::getCurrentPresetIndex() const
{
    return m_look.preset;
}

int ColorGradingLut::getPresetCount() const
{
    return static_cast<int>(m_presets.size());
}

float ColorGradingLut::getIntensity() const
{
    return m_intensity;
}

void ColorGradingLut::setIntensity(float intensity)
{
    m_intensity = std::clamp(intensity, 0.0f, 1.0f);
}

bool ColorGradingLut::isEnabled() const
{
    return m_look.isOn;
}

void ColorGradingLut::setEnabled(bool enabled)
{
    m_look.isOn = enabled;
    m_look.isUnreadInUse = false;
    if (!enabled || m_look.preset != 0 || m_presets.size() < 2)
    {
        return;
    }
    const auto sceneLook = std::find_if(m_presets.begin(), m_presets.end(),
        [this](const LutPreset& preset)
        { return !preset.namedFile.empty() && preset.namedFile == m_look.sceneFile; });
    select(sceneLook != m_presets.end() ? static_cast<int>(sceneLook - m_presets.begin()) : 1);
}

GLuint ColorGradingLut::createTexture3D(const std::vector<unsigned char>& data, int size)
{
    GLuint texId = 0;
    glCreateTextures(GL_TEXTURE_3D, 1, &texId);

    glTextureStorage3D(texId, 1, GL_RGBA8, size, size, size);
    glTextureSubImage3D(texId, 0, 0, 0, 0, size, size, size,
                        GL_RGBA, GL_UNSIGNED_BYTE, data.data());

    glTextureParameteri(texId, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(texId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(texId, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(texId, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(texId, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    return texId;
}

void ColorGradingLut::addGeneratedPreset(const std::string& name, int size,
                                          const ColorTransform& transform)
{
    std::vector<unsigned char> data(static_cast<size_t>(size * size * size) * 4);
    float maxIdx = static_cast<float>(size - 1);

    for (int b = 0; b < size; b++)
    {
        for (int g = 0; g < size; g++)
        {
            for (int r = 0; r < size; r++)
            {
                glm::vec3 input(
                    static_cast<float>(r) / maxIdx,
                    static_cast<float>(g) / maxIdx,
                    static_cast<float>(b) / maxIdx);

                glm::vec3 output = transform(input);
                output = glm::clamp(output, 0.0f, 1.0f);

                size_t idx = static_cast<size_t>((b * size * size + g * size + r)) * 4;
                data[idx + 0] = static_cast<unsigned char>(output.r * 255.0f + 0.5f);
                data[idx + 1] = static_cast<unsigned char>(output.g * 255.0f + 0.5f);
                data[idx + 2] = static_cast<unsigned char>(output.b * 255.0f + 0.5f);
                data[idx + 3] = 255;
            }
        }
    }

    GLuint texId = createTexture3D(data, size);

    LutPreset preset;
    preset.name = name;
    preset.textureId = texId;
    preset.size = size;
    m_presets.push_back(preset);
}

} // namespace Vestige
