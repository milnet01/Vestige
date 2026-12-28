// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/accessibility_settings_page.h"

#include "core/accessibility_wire_strings.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "localization/localization_service.h"
#include "ui/settings_page_layout.h"
#include "ui/ui_canvas.h"
#include "ui/ui_button.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_frame_hook.h"
#include "ui/ui_scroll_rows.h"
#include "ui/ui_slider.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace Vestige
{

namespace
{

using namespace SettingsPageLayout;

// Option labels, in the order of the stored strings they stand for
// (core/accessibility_wire_strings.h, which the editor's Accessibility tab
// also reads).
constexpr const char* kScaleOptions[] = {
    "ui.settings.accessibility.ui_scale.auto",
    "ui.settings.accessibility.ui_scale.1_0x",
    "ui.settings.accessibility.ui_scale.1_25x",
    "ui.settings.accessibility.ui_scale.1_5x",
    "ui.settings.accessibility.ui_scale.2_0x",
};
static_assert(std::size(kScaleOptions) == kUiScaleSettingWireStrings.size());

constexpr const char* kSubtitleSizeOptions[] = {
    "ui.settings.accessibility.subtitle_size.small",
    "ui.settings.accessibility.subtitle_size.medium",
    "ui.settings.accessibility.subtitle_size.large",
    "ui.settings.accessibility.subtitle_size.xl",
};
static_assert(std::size(kSubtitleSizeOptions) == kSubtitleSizeWireStrings.size());

constexpr const char* kNarratorStyleOptions[] = {
    "ui.settings.accessibility.narrator_style.italic",
    "ui.settings.accessibility.narrator_style.colour",
};
static_assert(std::size(kNarratorStyleOptions) == kNarratorStyleWireStrings.size());

constexpr const char* kColourVisionOptions[] = {
    "ui.settings.accessibility.colour_vision.none",
    "ui.settings.accessibility.colour_vision.protanopia",
    "ui.settings.accessibility.colour_vision.deuteranopia",
    "ui.settings.accessibility.colour_vision.tritanopia",
};
static_assert(std::size(kColourVisionOptions) == kColorVisionWireStrings.size());

constexpr const char* kRowLabels[] = {
    "ui.settings.accessibility.ui_scale",
    "ui.settings.accessibility.high_contrast",
    "ui.settings.accessibility.reduced_motion",
    "ui.settings.accessibility.subtitles",
    "ui.settings.accessibility.subtitle_size",
    "ui.settings.accessibility.narrator_style",
    "ui.settings.accessibility.colour_vision",
    "ui.settings.accessibility.photosensitive",
    "ui.settings.accessibility.fog",
    "ui.settings.accessibility.fog_intensity",
    "ui.settings.accessibility.volumetric_fog",
    "ui.settings.accessibility.god_rays",
    "ui.settings.accessibility.dynamic_gi",
    "ui.settings.accessibility.freeze_gi",
    "ui.settings.accessibility.safe_preset",
};

constexpr const char* kSafePresetButtonKey = "ui.settings.accessibility.safe_preset_apply";

template <std::size_t N>
std::string valueAt(const std::array<const char*, N>& values, int index)
{
    return values[static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(N) - 1))];
}

/// The index of @a value in @a values, or 0 when absent.
template <std::size_t N>
int wireIndexOrFirst(const std::array<const char*, N>& values, const std::string& value)
{
    return std::max(0, wireStringIndex(values, value));
}

/// Connects @a box so a toggle writes its new state through @a write.
template <typename Write>
void bindCheckbox(UICheckbox* box, SettingsEditor* ed, Write write)
{
    box->onClick.connect([ed, box, write]
    {
        ed->mutate([on = box->checked, &write](Settings& s) { write(s.accessibility, on); });
    });
}

} // namespace

AccessibilitySettingsPage buildAccessibilitySettingsPage(UICanvas& canvas, const UITheme& theme,
                                                         TextRenderer* text,
                                                         SettingsEditor& editor)
{
    AccessibilitySettingsPage page;

    auto root = makePageRoot(theme, std::size(kRowLabels));
    page.root = root.get();
    addRowLabels(*root, kRowLabels, std::size(kRowLabels), theme, text);

    auto scale         = makeDropdown(kScaleOptions, theme, text, 0, kRowLabels[0]);
    auto highContrast  = makeCheckbox(theme, text, 1, kRowLabels[1]);
    auto reducedMotion = makeCheckbox(theme, text, 2, kRowLabels[2]);
    auto subtitles     = makeCheckbox(theme, text, 3, kRowLabels[3]);
    auto subtitleSize  = makeDropdown(kSubtitleSizeOptions, theme, text, 4, kRowLabels[4]);
    auto narratorStyle = makeDropdown(kNarratorStyleOptions, theme, text, 5, kRowLabels[5]);
    auto colourVision  = makeDropdown(kColourVisionOptions, theme, text, 6, kRowLabels[6]);
    auto photosafe     = makeCheckbox(theme, text, 7, kRowLabels[7]);
    auto fog           = makeCheckbox(theme, text, 8, kRowLabels[8]);
    auto fogIntensity  = makeSlider(theme, text, 9, kRowLabels[9], 0.0f, 1.0f, 0.05f,
                                    percentText);
    auto volumetricFog = makeCheckbox(theme, text, 10, kRowLabels[10]);
    auto godRays       = makeCheckbox(theme, text, 11, kRowLabels[11]);
    auto dynamicGi     = makeCheckbox(theme, text, 12, kRowLabels[12]);
    auto freezeGi      = makeCheckbox(theme, text, 13, kRowLabels[13]);

    // One click to the safe visual preset (3D_E-1060): the row label on the
    // left, the button on the right.
    auto safePreset = std::make_unique<UIButton>();
    safePreset->label        = std::string(tr(kSafePresetButtonKey));
    safePreset->position     = controlPosition(14, theme);
    safePreset->size         = glm::vec2(320.0f, 40.0f) * theme.defaultTextScale;
    safePreset->small        = true;  // a row holds a 40 px control
    safePreset->style        = UIButtonStyle::DEFAULT;
    safePreset->theme        = &theme;
    safePreset->textRenderer = text;
    safePreset->accessible().label = std::string(tr(kRowLabels[14]));
    page.safePreset = safePreset.get();

    page.interfaceScale     = scale.get();
    page.highContrast       = highContrast.get();
    page.reducedMotion      = reducedMotion.get();
    page.subtitles          = subtitles.get();
    page.subtitleSize       = subtitleSize.get();
    page.narratorStyle      = narratorStyle.get();
    page.colourVisionFilter = colourVision.get();
    page.photosensitiveSafe = photosafe.get();
    page.fog                = fog.get();
    page.fogIntensity       = fogIntensity.get();
    page.volumetricFog      = volumetricFog.get();
    page.godRays            = godRays.get();
    page.dynamicLighting    = dynamicGi.get();
    page.freezeLighting     = freezeGi.get();

    SettingsEditor* ed = &editor;
    page.safePreset->onClick.connect([ed] { ed->applySafeVisualPreset(); });
    page.interfaceScale->onSelectionChanged.connect([ed](int i)
    {
        ed->mutate([v = valueAt(kUiScaleSettingWireStrings, i)](Settings& s) { s.accessibility.uiScalePreset = v; });
    });
    page.subtitleSize->onSelectionChanged.connect([ed](int i)
    {
        ed->mutate([v = valueAt(kSubtitleSizeWireStrings, i)](Settings& s) { s.accessibility.subtitleSize = v; });
    });
    page.narratorStyle->onSelectionChanged.connect([ed](int i)
    {
        ed->mutate([v = valueAt(kNarratorStyleWireStrings, i)](Settings& s) { s.accessibility.subtitleNarratorStyle = v; });
    });
    page.colourVisionFilter->onSelectionChanged.connect([ed](int i)
    {
        ed->mutate([v = valueAt(kColorVisionWireStrings, i)](Settings& s) { s.accessibility.colorVisionFilter = v; });
    });
    page.fogIntensity->onValueChanged.connect([ed](float v)
    {
        ed->mutate([v](Settings& s) { s.accessibility.postProcess.fogIntensityScale = v; });
    });

    bindCheckbox(page.highContrast, ed,
                 [](AccessibilitySettings& a, bool on) { a.highContrast = on; });
    bindCheckbox(page.reducedMotion, ed,
                 [](AccessibilitySettings& a, bool on) { a.reducedMotion = on; });
    bindCheckbox(page.subtitles, ed,
                 [](AccessibilitySettings& a, bool on) { a.subtitlesEnabled = on; });
    bindCheckbox(page.photosensitiveSafe, ed,
                 [](AccessibilitySettings& a, bool on) { a.photosensitiveSafety.enabled = on; });
    bindCheckbox(page.fog, ed,
                 [](AccessibilitySettings& a, bool on) { a.postProcess.fogEnabled = on; });
    bindCheckbox(page.volumetricFog, ed,
                 [](AccessibilitySettings& a, bool on) { a.postProcess.volumetricFogEnabled = on; });
    bindCheckbox(page.godRays, ed,
                 [](AccessibilitySettings& a, bool on) { a.postProcess.godRaysEnabled = on; });
    bindCheckbox(page.dynamicLighting, ed,
                 [](AccessibilitySettings& a, bool on) { a.postProcess.dynamicGiEnabled = on; });
    bindCheckbox(page.freezeLighting, ed,
                 [](AccessibilitySettings& a, bool on) { a.postProcess.reduceMotionGi = on; });

    // Copies pending() into the controls before they draw, every frame.
    // Inside the page's container: it runs only while the page shows.
    root->addChild(std::make_unique<UIFrameHook>([ed, page]()
    {
        const AccessibilitySettings& a = ed->pending().accessibility;
        page.interfaceScale->selectedIndex     = wireIndexOrFirst(kUiScaleSettingWireStrings, a.uiScalePreset);
        page.highContrast->checked             = a.highContrast;
        page.reducedMotion->checked            = a.reducedMotion;
        page.subtitles->checked                = a.subtitlesEnabled;
        page.subtitleSize->selectedIndex       = wireIndexOrFirst(kSubtitleSizeWireStrings, a.subtitleSize);
        page.narratorStyle->selectedIndex      = wireIndexOrFirst(kNarratorStyleWireStrings, a.subtitleNarratorStyle);
        page.colourVisionFilter->selectedIndex = wireIndexOrFirst(kColorVisionWireStrings, a.colorVisionFilter);
        page.photosensitiveSafe->checked       = a.photosensitiveSafety.enabled;
        page.fog->checked                      = a.postProcess.fogEnabled;
        page.fogIntensity->value = std::clamp(a.postProcess.fogIntensityScale, 0.0f, 1.0f);
        page.volumetricFog->checked            = a.postProcess.volumetricFogEnabled;
        page.godRays->checked                  = a.postProcess.godRaysEnabled;
        page.dynamicLighting->checked          = a.postProcess.dynamicGiEnabled;
        page.freezeLighting->checked           = a.postProcess.reduceMotionGi;
    }));

    root->addChild(std::move(scale));
    root->addChild(std::move(highContrast));
    root->addChild(std::move(reducedMotion));
    root->addChild(std::move(subtitles));
    root->addChild(std::move(subtitleSize));
    root->addChild(std::move(narratorStyle));
    root->addChild(std::move(colourVision));
    root->addChild(std::move(photosafe));
    root->addChild(std::move(fog));
    root->addChild(std::move(fogIntensity));
    root->addChild(std::move(volumetricFog));
    root->addChild(std::move(godRays));
    root->addChild(std::move(dynamicGi));
    root->addChild(std::move(freezeGi));
    root->addChild(std::move(safePreset));
    canvas.addElement(std::move(root));
    return page;
}

std::vector<std::string_view> accessibilitySettingsPageKeys()
{
    std::vector<std::string_view> keys(std::begin(kRowLabels), std::end(kRowLabels));
    keys.push_back(kSafePresetButtonKey);
    keys.insert(keys.end(), std::begin(kScaleOptions), std::end(kScaleOptions));
    keys.insert(keys.end(), std::begin(kSubtitleSizeOptions), std::end(kSubtitleSizeOptions));
    keys.insert(keys.end(), std::begin(kNarratorStyleOptions), std::end(kNarratorStyleOptions));
    keys.insert(keys.end(), std::begin(kColourVisionOptions), std::end(kColourVisionOptions));
    return keys;
}

} // namespace Vestige
