// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/controls_settings_page.h"

#include "core/settings.h"
#include "core/settings_editor.h"
#include "ui/settings_page_layout.h"
#include "ui/ui_canvas.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_frame_hook.h"
#include "ui/ui_scroll_rows.h"
#include "ui/ui_slider.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

using namespace SettingsPageLayout;

constexpr const char* kRowLabels[] = {
    "ui.settings.controls.mouse_sensitivity",
    "ui.settings.controls.invert_mouse",
    "ui.settings.controls.invert_gamepad",
    "ui.settings.controls.left_dead_zone",
    "ui.settings.controls.right_dead_zone",
};

std::string twoDecimals(float v)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(v));
    return buffer;
}

} // namespace

ControlsSettingsPage buildControlsSettingsPage(UICanvas& canvas, const UITheme& theme,
                                               TextRenderer* text, SettingsEditor& editor)
{
    ControlsSettingsPage page;

    auto root = makePageRoot(theme, std::size(kRowLabels));
    page.root = root.get();
    addRowLabels(*root, kRowLabels, std::size(kRowLabels), theme, text);

    auto sensitivity = makeSlider(theme, text, 0, kRowLabels[0], kMinMouseSensitivity,
                                  kMaxMouseSensitivity, 0.1f, twoDecimals);
    auto invert      = makeCheckbox(theme, text, 1, kRowLabels[1]);
    auto invertPad   = makeCheckbox(theme, text, 2, kRowLabels[2]);
    auto leftZone    = makeSlider(theme, text, 3, kRowLabels[3], 0.0f,
                                  kMaxGamepadDeadzone, 0.05f, percentText);
    auto rightZone   = makeSlider(theme, text, 4, kRowLabels[4], 0.0f,
                                  kMaxGamepadDeadzone, 0.05f, percentText);
    page.mouseSensitivity   = sensitivity.get();
    page.invertMouse        = invert.get();
    page.invertGamepad      = invertPad.get();
    page.leftStickDeadZone  = leftZone.get();
    page.rightStickDeadZone = rightZone.get();

    SettingsEditor* ed = &editor;
    page.mouseSensitivity->onValueChanged.connect([ed](float v)
    {
        ed->mutate([v](Settings& s) { s.controls.mouseSensitivity = v; });
    });
    UICheckbox* invertBox = page.invertMouse;
    invertBox->onClick.connect([ed, invertBox]
    {
        ed->mutate([on = invertBox->checked](Settings& s) { s.controls.invertY = on; });
    });
    UICheckbox* invertPadBox = page.invertGamepad;
    invertPadBox->onClick.connect([ed, invertPadBox]
    {
        ed->mutate([on = invertPadBox->checked](Settings& s) { s.controls.gamepadInvertY = on; });
    });
    page.leftStickDeadZone->onValueChanged.connect([ed](float v)
    {
        ed->mutate([v](Settings& s) { s.controls.gamepadDeadzoneLeft = v; });
    });
    page.rightStickDeadZone->onValueChanged.connect([ed](float v)
    {
        ed->mutate([v](Settings& s) { s.controls.gamepadDeadzoneRight = v; });
    });

    // Copies pending() into the controls before they draw, every frame.
    // Inside the page's container: it runs only while the page shows.
    root->addChild(std::make_unique<UIFrameHook>([ed, page]()
    {
        const ControlsSettings& c = ed->pending().controls;
        page.mouseSensitivity->value =
            std::clamp(c.mouseSensitivity, kMinMouseSensitivity, kMaxMouseSensitivity);
        page.invertMouse->checked = c.invertY;
        page.invertGamepad->checked = c.gamepadInvertY;
        page.leftStickDeadZone->value  = std::clamp(c.gamepadDeadzoneLeft, 0.0f, kMaxGamepadDeadzone);
        page.rightStickDeadZone->value = std::clamp(c.gamepadDeadzoneRight, 0.0f, kMaxGamepadDeadzone);
    }));

    root->addChild(std::move(sensitivity));
    root->addChild(std::move(invert));
    root->addChild(std::move(invertPad));
    root->addChild(std::move(leftZone));
    root->addChild(std::move(rightZone));
    canvas.addElement(std::move(root));
    return page;
}

void restoreControlsPageDefaults(SettingsEditor& editor)
{
    editor.mutate([](Settings& s)
    {
        const ControlsSettings defaults{};
        s.controls.mouseSensitivity     = defaults.mouseSensitivity;
        s.controls.invertY              = defaults.invertY;
        s.controls.gamepadInvertY       = defaults.gamepadInvertY;
        s.controls.gamepadDeadzoneLeft  = defaults.gamepadDeadzoneLeft;
        s.controls.gamepadDeadzoneRight = defaults.gamepadDeadzoneRight;
    });
}

std::vector<std::string_view> controlsSettingsPageKeys()
{
    return {std::begin(kRowLabels), std::end(kRowLabels)};
}

} // namespace Vestige
