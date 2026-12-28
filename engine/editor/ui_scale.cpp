// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_scale.cpp
/// @brief EditorUiScale implementation.
#include "editor/ui_scale.h"

#include "core/accessibility_wire_strings.h"
#include "editor/dialog_layout.h"
#include "ui/ui_theme.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cstddef>
#include <locale>
#include <sstream>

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
    const ImVec2 screen = ImGui::GetMainViewport()->Size;
    const bool isMinimised = ImGui::GetFrameCount() > 0 && (screen.x <= 0.0f || screen.y <= 0.0f);
    if (scale == m_scale || isMinimised)  // no room to fit windows into: wait for it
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

    scaleWindows(m_scale, scale);
    m_scale = scale;
    ImGui::MarkIniSettingsDirty();  // the layout file states the scale
}

void EditorUiScale::saveWithLayout()
{
    ImGuiSettingsHandler handler;
    handler.TypeName = "EditorUiScale";
    handler.TypeHash = ImHashStr(handler.TypeName);
    handler.UserData = this;
    handler.ReadInitFn = [](ImGuiContext*, ImGuiSettingsHandler* self)
    {
        auto* uiScale = static_cast<EditorUiScale*>(self->UserData);
        uiScale->m_savedScale = 1.0f;  // a file that states none
        uiScale->m_windowPlaces.clear();
    };
    handler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler* self, const char*)
    {
        return self->UserData;
    };
    handler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void* entry, const char* line)
    {
        static_cast<EditorUiScale*>(entry)->readLayoutLine(line);
    };
    // Registered after ImGui's own window handler, so the windows are read.
    handler.ApplyAllFn = [](ImGuiContext*, ImGuiSettingsHandler* self)
    {
        auto* uiScale = static_cast<EditorUiScale*>(self->UserData);
        uiScale->scaleWindows(uiScale->m_savedScale, uiScale->m_scale);
    };
    handler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* self, ImGuiTextBuffer* out)
    {
        const std::string text = static_cast<EditorUiScale*>(self->UserData)->layoutText();
        if (!text.empty())
        {
            out->appendf("[%s][Data]\n%s\n", self->TypeName, text.c_str());
        }
    };
    ImGui::AddSettingsHandler(&handler);
}

std::string EditorUiScale::layoutText() const
{
    if (m_scale == 1.0f)
    {
        return {};  // every window has its own size and place
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(9);  // a float reads back the same
    out << "Scale=" << m_scale << '\n';
    for (const auto& [id, place] : m_windowPlaces)
    {
        out << "Window=" << id;
        for (const ImVec2& pair : {place.unscaledSize, place.originalPos, place.sizeSet, place.posSet})
        {
            out << ' ' << pair.x << ' ' << pair.y;
        }
        out << '\n';
    }
    return out.str();
}

void EditorUiScale::readLayoutLine(const std::string& line)
{
    const std::size_t equals = line.find('=');
    if (equals == std::string::npos)
    {
        return;
    }
    const std::string key = line.substr(0, equals);
    std::istringstream in(line.substr(equals + 1));
    in.imbue(std::locale::classic());
    if (key == "Scale")
    {
        float scale = 0.0f;
        if (in >> scale && scale >= 1.0f && scale <= MAX_SCREEN_UI_SCALE)
        {
            m_savedScale = scale;
        }
    }
    else if (key == "Window")
    {
        ImGuiID id = 0;
        WindowPlace place;
        in >> id;
        for (ImVec2* pair : {&place.unscaledSize, &place.originalPos, &place.sizeSet, &place.posSet})
        {
            in >> pair->x >> pair->y;
        }
        if (in)
        {
            m_windowPlaces[id] = place;
        }
    }
}

namespace
{

/// @brief The part of the screen below the menu bar.
ImRect areaForWindows()
{
    const ImGuiViewport* screen = ImGui::GetMainViewport();
    if (screen->Size.x > 0.0f)
    {
        return ImRect(screen->WorkPos, ImVec2(screen->WorkPos.x + screen->WorkSize.x,
                                              screen->WorkPos.y + screen->WorkSize.y));
    }
    // The layout file is read before the first frame has set the screen up.
    const ImGuiStyle& style = ImGui::GetStyle();
    const float menuBar = NORMAL_FONT_SIZE * style.FontScaleMain + style.FramePadding.y * 2.0f;
    return ImRect(ImVec2(0.0f, menuBar), ImGui::GetIO().DisplaySize);
}

} // namespace

const EditorUiScale::WindowPlace& EditorUiScale::scaledPlace(ImGuiID id, ImVec2 size, ImVec2 pos,
                                                             float oldScale, float newScale)
{
    WindowPlace& place = m_windowPlaces[id];
    const bool isSizeOurs = size.x == place.sizeSet.x && size.y == place.sizeSet.y;
    if (!isSizeOurs)
    {
        place.unscaledSize = ImVec2(size.x / oldScale, size.y / oldScale);
    }
    const bool isPosOurs = pos.x == place.posSet.x && pos.y == place.posSet.y;
    if (!isPosOurs)
    {
        place.originalPos = pos;
    }

    size = place.unscaledSize;
    pos = place.originalPos;
    if (newScale != 1.0f)
    {
        const ImRect area = areaForWindows();
        size = ImVec2(std::max(1.0f, std::min(size.x * newScale, area.GetWidth() * 0.95f)),
                      std::max(1.0f, std::min(size.y * newScale, area.GetHeight() * 0.95f)));
        // Far enough left and up to show all of it.
        pos.x = std::max(area.Min.x, std::min(pos.x, area.Max.x - size.x));
        pos.y = std::max(area.Min.y, std::min(pos.y, area.Max.y - size.y));
    }
    // ImGui keeps whole pixels.
    place.sizeSet = ImTrunc(size);
    place.posSet = ImTrunc(pos);
    return place;
}

void EditorUiScale::scaleWindows(float oldScale, float newScale)
{
    if (oldScale == newScale)
    {
        return;
    }
    constexpr ImGuiWindowFlags PLACED_BY_OTHERS =
        ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoSavedSettings;

    ImGuiContext& context = *ImGui::GetCurrentContext();
    for (ImGuiWindow* window : context.Windows)
    {
        const bool isSelfSizing = (window->Flags & ImGuiWindowFlags_AlwaysAutoResize) != 0;
        const bool isDocked = window->DockId != 0 || window->DockNodeAsHost != nullptr;
        // A modal box, such as a file browser, keeps its size; a menu does not,
        // nor does a box that sizes itself, and both choose their place.
        const bool isPlacedOnOpening = (window->Flags & ImGuiWindowFlags_Popup) != 0
                                       && (isSelfSizing || (window->Flags & ImGuiWindowFlags_Modal) == 0);
        if ((window->Flags & PLACED_BY_OTHERS) != 0 || isPlacedOnOpening || isDocked
            || window->IsFallbackWindow)
        {
            continue;
        }
        const WindowPlace& place =
            scaledPlace(window->ID, window->SizeFull, window->Pos, oldScale, newScale);
        if (!isSelfSizing)
        {
            ImGui::SetWindowSize(window, place.sizeSet, ImGuiCond_Always);
        }
        ImGui::SetWindowPos(window, place.posSet, ImGuiCond_Always);
    }

    // Windows the layout file has and this session has not opened yet.
    for (ImGuiWindowSettings* saved = context.SettingsWindows.begin(); saved != nullptr;
         saved = context.SettingsWindows.next_chunk(saved))
    {
        if (saved->IsChild || saved->DockId != 0 || saved->Size.x <= 0 || saved->Size.y <= 0
            || ImGui::FindWindowByID(saved->ID) != nullptr)
        {
            continue;
        }
        const WindowPlace& place =
            scaledPlace(saved->ID, ImVec2(saved->Size.x, saved->Size.y),
                        ImVec2(saved->Pos.x, saved->Pos.y), oldScale, newScale);
        saved->Size = ImVec2ih(place.sizeSet);
        saved->Pos = ImVec2ih(place.posSet);
    }
}

} // namespace Vestige
