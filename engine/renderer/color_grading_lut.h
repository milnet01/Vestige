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

/// @brief Which look shows, and which loaded one belongs to the open scene.
struct ColorLookState
{
    int preset = 0;     ///< Index of the look; 0 is the neutral one.
    bool isOn = false;  ///< Off shows neutral colours; `preset` stays, to be turned on again.
    std::filesystem::path sceneFile;  ///< The scene's loaded .cube file, absolute; empty for none.
    /// The scene uses sceneFile, but it could not be read, so neutral colours show.
    bool isUnreadInUse = false;
};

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

    /// @brief Loads a .cube LUT file and selects it, as the scene's look. Its
    ///        preset replaces the one the same file gave before, or joins the
    ///        end of the list. A file whose reading throws is refused.
    ColorGradeLoad loadCubeFile(const std::string& filePath, const std::string& name,
                                CubeFileSource source);

    /// @brief Binds the current LUT texture to the specified texture unit.
    void bind(unsigned int unit) const;

    /// @brief The next step of the round that F8 makes: off, each preset but the
    ///        neutral one, off again. A loaded one becomes the scene's look.
    void nextPreset();

    /// @brief Gets the name of the current preset.
    std::string getCurrentPresetName() const;

    /// @brief The loaded .cube file that belongs to the open scene, absolute, in
    ///        use or not. It stays until another file's look is chosen or the
    ///        scene is replaced (forgetLoadedLooks()).
    const std::filesystem::path& getSceneLookFile() const { return m_look.sceneFile; }

    /// @brief Whether the scene uses its loaded look: it shows, or would if its
    ///        file could be read (setUnreadSceneLook()).
    bool isSceneLookInUse() const;

    /// @brief Forgets every loaded file, for a scene that is replaced. When one of
    ///        them was selected, color grading is off; a built-in look stays.
    void forgetLoadedLooks();

    /// @brief Makes @p file, which could not be read, the scene's look, and turns
    ///        color grading off.
    /// @param isInUse What isSceneLookInUse() says until the user changes the look.
    void setUnreadSceneLook(const std::filesystem::path& file, bool isInUse);

    /// @brief What to give restoreState() to undo changes made in between.
    const ColorLookState& getState() const { return m_look; }
    void restoreState(const ColorLookState& state);

    /// @brief Gets the index of the current preset.
    int getCurrentPresetIndex() const;

    /// @brief Gets the total number of loaded presets.
    int getPresetCount() const;

    float getIntensity() const;
    void setIntensity(float intensity);

    bool isEnabled() const;
    /// @brief Turning it on brings back the look it was turned off with. With
    ///        none, the scene's loaded look, or else the first built-in one.
    void setEnabled(bool enabled);

private:
    /// @brief loadCubeFile(), but it may throw.
    ColorGradeLoad readCubeFile(const std::string& filePath, const std::string& name,
                                CubeFileSource source);

    /// @brief Shows preset @p index. A loaded one becomes the scene's look.
    void select(int index);

    GLuint createTexture3D(const std::vector<unsigned char>& data, int size);

    /// @brief Generates a LUT by applying a color transform to each entry.
    using ColorTransform = std::function<glm::vec3(const glm::vec3&)>;
    void addGeneratedPreset(const std::string& name, int size, const ColorTransform& transform);

    std::vector<LutPreset> m_presets;
    ColorLookState m_look;
    float m_intensity = 1.0f;
};

} // namespace Vestige
