// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file color_grading_lut.h
/// @brief 3D LUT management for color grading post-processing.
#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief A loaded LUT preset with its display name and GL texture.
struct LutPreset
{
    std::string name;
    GLuint textureId = 0;
    int size = 0;
    std::filesystem::path file;  ///< The .cube file it came from; empty for a built-in one.
    std::filesystem::path namedFile;  ///< The same file, absolute, with no link followed.
};

enum class CubeFileSource;

/// @brief How loading a .cube file ended.
enum class ColorGradeLoad
{
    FAILED,             ///< Nothing changed; the log says why.
    LOADED,
    LOADED_OTHER_RANGE  ///< In use, but made for colours outside 0 to 1, so its colours are off.
};

/// @brief What to tell the user who loaded the look @p name.
std::string colorGradeLoadMessage(ColorGradeLoad result, const std::string& name);

/// @brief Manages 3D LUT textures for color grading post-processing.
class ColorGradingLut
{
public:
    ColorGradingLut();
    ~ColorGradingLut();

    ColorGradingLut(const ColorGradingLut&) = delete;
    ColorGradingLut& operator=(const ColorGradingLut&) = delete;

    ColorGradingLut(ColorGradingLut&& other) noexcept;
    ColorGradingLut& operator=(ColorGradingLut&& other) noexcept;

    /// @brief Generates the neutral LUT and built-in presets.
    void initialize();

    /// @brief Loads a .cube LUT file and selects it. Its preset replaces the
    ///        one the same file gave before, or joins the end of the list.
    ColorGradeLoad loadCubeFile(const std::string& filePath, const std::string& name,
                                CubeFileSource source);

    /// @brief Binds the current LUT texture to the specified texture unit.
    void bind(unsigned int unit) const;

    /// @brief Cycles to the next LUT preset.
    void nextPreset();

    /// @brief Gets the name of the current preset.
    std::string getCurrentPresetName() const;

    /// @brief The .cube file of the look in use, absolute. Empty when the look is
    ///        built in or color grading is off. After useNeutral(), the file it was given.
    std::filesystem::path getLookFile() const;

    /// @brief Turns color grading off, back at the neutral preset.
    /// @param unreadFile A look file that could not be loaded. getLookFile() names
    ///        it until the user changes the look, so that a scene keeps its path.
    void useNeutral(const std::filesystem::path& unreadFile = {});

    /// @brief Gets the index of the current preset.
    int getCurrentPresetIndex() const;

    /// @brief Gets the total number of loaded presets.
    int getPresetCount() const;

    float getIntensity() const;
    void setIntensity(float intensity);

    bool isEnabled() const;
    void setEnabled(bool enabled);

private:
    GLuint createTexture3D(const std::vector<unsigned char>& data, int size);

    /// @brief Generates a LUT by applying a color transform to each entry.
    using ColorTransform = std::function<glm::vec3(const glm::vec3&)>;
    void addGeneratedPreset(const std::string& name, int size, const ColorTransform& transform);

    std::vector<LutPreset> m_presets;
    int m_currentPreset = 0;
    float m_intensity = 1.0f;
    bool m_enabled = false;
    std::filesystem::path m_unreadFile;  ///< See useNeutral()
};

} // namespace Vestige
