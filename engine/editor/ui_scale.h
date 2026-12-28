// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_scale.h
/// @brief How large the editor's text, spacing and handles are drawn.
#pragma once

#include <imgui.h>  // before ImGuizmo.h, which needs it
#include <ImGuizmo.h>
#include <implot.h>

#include <string>
#include <unordered_map>

namespace Vestige
{

/// @brief The largest scale taken from a screen, for a laptop at 300 %.
inline constexpr float MAX_SCREEN_UI_SCALE = 3.0f;

/// @brief The scale the editor is drawn at.
/// @param uiScalePreset The `accessibility.uiScalePreset` setting. A size the
///        user chose wins; "auto", no choice made, takes the screen's scale.
/// @param screenScale The scale the system reports for the window's screen.
///        Kept from 1, as the text never gets smaller than its normal size
///        and some virtual screens report 0, to MAX_SCREEN_UI_SCALE.
float editorUiScale(const std::string& uiScalePreset, float screenScale);

/// @brief Draws the whole of ImGui at a chosen scale, and keeps the unscaled
///        style, so that a new scale never builds on the last one and 1 is
///        exactly the original look.
class EditorUiScale
{
public:
    /// @brief Remembers the current styles as the look at scale 1. Call it
    ///        once the theme is set.
    void captureStyle();

    /// @brief Scales text, spacing, gizmo handles, plots and floating windows.
    ///        Does nothing when @a scale is already in use. Call it between
    ///        frames, before ImGui::NewFrame().
    void apply(float scale);

    /// @brief Keeps the scale in ImGui's layout file, beside the window sizes it
    ///        is part of, so that a window saved at one scale opens rightly at
    ///        another. Call it once, before the first frame; this object must
    ///        then outlive the ImGui context.
    void saveWithLayout();

    /// @brief The scale in use.
    float current() const { return m_scale; }

private:
    /// A floating window as it was before scales changed it.
    struct WindowPlace
    {
        ImVec2 unscaledSize;
        ImVec2 originalPos;
        ImVec2 sizeSet;  ///< What the last change gave it; differs once the user resizes it.
        ImVec2 posSet;
    };

    /// @brief Resizes floating windows with their text, within the screen: those
    ///        on show and those the layout file has.
    void scaleWindows(float oldScale, float newScale);

    /// @brief Works out and remembers where one window goes; sizeSet and posSet
    ///        of the result are its new size and position.
    const WindowPlace& scaledPlace(ImGuiID id, ImVec2 size, ImVec2 pos,
                                   float oldScale, float newScale);

    std::string layoutText() const;
    void readLayoutLine(const std::string& line);

    float m_scale = 1.0f;
    float m_savedScale = 1.0f;  ///< What the layout file was saved at.
    ImGuiStyle m_style;
    ImGuizmo::Style m_gizmoStyle;
    ImPlotStyle m_plotStyle;
    std::unordered_map<ImGuiID, WindowPlace> m_windowPlaces;
};

} // namespace Vestige
