// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_scale.cpp
/// @brief EditorUiScale implementation.
#include "editor/ui_scale.h"

#include "core/accessibility_wire_strings.h"
#include "ui/ui_theme.h"

#include <imgui_internal.h>

#include <algorithm>

namespace Vestige
{

float editorUiScale(const std::string& uiScalePreset, float screenScale)
{
    const int chosen = wireStringIndex(kUiScaleWireStrings, uiScalePreset);
    if (chosen >= 0)
    {
        return scaleFactorOf(static_cast<UIScalePreset>(chosen));
    }
    // Written so that a NaN gives 1.
    return screenScale > 1.0f ? std::min(screenScale, MAX_SCREEN_UI_SCALE) : 1.0f;
}

void EditorUiScale::captureStyle()
{
    m_style = ImGui::GetStyle();
    m_gizmoStyle = ImGuizmo::GetStyle();
    if (ImPlot::GetCurrentContext() != nullptr)
    {
        m_plotStyle = ImPlot::GetStyle();
    }
    m_scale = 1.0f;
}

void EditorUiScale::apply(float scale)
{
    if (scale == m_scale)
    {
        return;
    }

    ImGuiStyle style = m_style;
    // ImGui fills this one in from the font on the first frame.
    style.FontSizeBase = ImGui::GetStyle().FontSizeBase;
    ImGuizmo::Style gizmo = m_gizmoStyle;
    ImPlotStyle plot = m_plotStyle;
    if (scale != 1.0f)
    {
        style.ScaleAllSizes(scale);
        style.FontScaleMain = m_style.FontScaleMain * scale;

        for (float* size : {&gizmo.TranslationLineThickness, &gizmo.TranslationLineArrowSize,
                            &gizmo.RotationLineThickness, &gizmo.RotationOuterLineThickness,
                            &gizmo.ScaleLineThickness, &gizmo.ScaleLineCircleSize,
                            &gizmo.HatchedAxisLineThickness, &gizmo.CenterCircleSize})
        {
            *size *= scale;
        }
        // Not PlotMinSize: a plot in a narrow panel would no longer fit it.
        for (ImVec2* size : {&plot.MajorTickLen, &plot.MinorTickLen, &plot.PlotPadding,
                             &plot.LabelPadding, &plot.LegendPadding, &plot.LegendInnerPadding,
                             &plot.LegendSpacing, &plot.MousePosPadding, &plot.AnnotationPadding})
        {
            *size = ImVec2(size->x * scale, size->y * scale);
        }
    }
    ImGui::GetStyle() = style;
    ImGuizmo::GetStyle() = gizmo;
    if (ImPlot::GetCurrentContext() != nullptr)
    {
        ImPlot::GetStyle() = plot;
    }

    scaleFloatingWindows(m_scale, scale);
    m_scale = scale;
}

void EditorUiScale::scaleFloatingWindows(float oldScale, float newScale)
{
    const ImGuiViewport* screen = ImGui::GetMainViewport();
    const ImVec2 most(screen->WorkSize.x * 0.95f, screen->WorkSize.y * 0.95f);
    constexpr ImGuiWindowFlags SIZED_BY_OTHERS =
        ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip
        | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;

    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
    {
        const bool isDocked = window->DockId != 0 || window->DockNodeAsHost != nullptr;
        if ((window->Flags & SIZED_BY_OTHERS) != 0 || isDocked || window->IsFallbackWindow)
        {
            continue;
        }

        WindowPlace& place = m_windowPlaces[window->ID];
        const bool isSizeOurs = window->SizeFull.x == place.sizeSet.x
                                && window->SizeFull.y == place.sizeSet.y;
        if (!isSizeOurs)
        {
            place.unscaledSize = ImVec2(window->SizeFull.x / oldScale,
                                        window->SizeFull.y / oldScale);
        }
        const bool isPosOurs = isSizeOurs && window->Pos.x == place.posSet.x
                               && window->Pos.y == place.posSet.y;
        if (!isPosOurs)
        {
            place.originalPos = window->Pos;
        }

        ImVec2 size = place.unscaledSize;
        ImVec2 pos = place.originalPos;
        if (newScale != 1.0f)
        {
            size = ImVec2(std::min(size.x * newScale, most.x), std::min(size.y * newScale, most.y));
            // Far enough left and up to show all of it.
            const ImVec2 end(screen->WorkPos.x + screen->WorkSize.x,
                             screen->WorkPos.y + screen->WorkSize.y);
            pos.x = std::max(screen->WorkPos.x, std::min(pos.x, end.x - size.x));
            pos.y = std::max(screen->WorkPos.y, std::min(pos.y, end.y - size.y));
        }
        ImGui::SetWindowSize(window, size, ImGuiCond_Always);
        ImGui::SetWindowPos(window, pos, ImGuiCond_Always);
        place.sizeSet = window->SizeFull;
        place.posSet = window->Pos;
    }
}

} // namespace Vestige
