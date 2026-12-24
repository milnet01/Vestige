// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/graphics_settings_page.h"

#include "ui/accessibility_settings_page.h"
#include "ui/audio_settings_page.h"
#include "ui/controls_settings_page.h"

#include "core/logger.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "localization/localization_service.h"
#include "localization/supported_languages.h"
#include "systems/ui_system.h"
#include "ui/menu_prefabs.h"
#include "ui/settings_page_layout.h"
#include "ui/ui_canvas.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_frame_hook.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_scroll_rows.h"
#include "ui/ui_slider.h"
#include "ui/ui_theme.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

using namespace SettingsPageLayout;

constexpr const char* kPresetOptions[] = {
    "ui.settings.graphics.preset.low",
    "ui.settings.graphics.preset.medium",
    "ui.settings.graphics.preset.high",
    "ui.settings.graphics.preset.ultra",
    "ui.settings.graphics.preset.custom",
};
constexpr QualityPreset kPresets[] = {
    QualityPreset::Low, QualityPreset::Medium, QualityPreset::High,
    QualityPreset::Ultra, QualityPreset::Custom,
};

constexpr const char* kAntiAliasOptions[] = {
    "ui.settings.graphics.aa.off",
    "ui.settings.graphics.aa.fxaa",
    "ui.settings.graphics.aa.smaa",
    "ui.settings.graphics.aa.taa",
    "ui.settings.graphics.aa.msaa4x",
};
constexpr AntiAliasMode kAntiAliasModes[] = {
    AntiAliasMode::NONE, AntiAliasMode::FXAA, AntiAliasMode::SMAA,
    AntiAliasMode::TAA, AntiAliasMode::MSAA_4X,
};

constexpr const char* kDetailOptions[] = {
    "ui.settings.graphics.detail.low",
    "ui.settings.graphics.detail.medium",
    "ui.settings.graphics.detail.high",
};

constexpr const char* kWindowOptions[] = {
    "ui.settings.graphics.window.windowed",
    "ui.settings.graphics.window.fullscreen",
};

constexpr const char* kRowLabels[] = {
    "ui.settings.graphics.preset",
    "ui.settings.graphics.render_scale",
    "ui.settings.graphics.anti_aliasing",
    "ui.settings.graphics.ambient_occlusion",
    "ui.settings.graphics.bloom",
    "ui.settings.graphics.volumetrics",
    "ui.settings.graphics.terrain_detail",
    "ui.settings.graphics.foliage_detail",
    "ui.settings.graphics.grass_detail",
    "ui.settings.graphics.tree_detail",
    "ui.settings.graphics.vsync",
    "ui.settings.graphics.window_mode",
    "ui.settings.graphics.language",
};

/// The language dropdown: one option per shipped language, valued by its code
/// and labelled with its English name, which every bundled font draws
/// (3D_E-1052).
std::unique_ptr<UIDropdown> makeLanguageDropdown(const UITheme& theme, TextRenderer* text,
                                                 int row, const char* labelKey)
{
    const std::vector<const char*> keys(kSupportedLanguages.size(), "");
    auto d = makeDropdown(keys.data(), keys.size(), theme, text, row, labelKey);
    for (std::size_t i = 0; i < kSupportedLanguages.size(); ++i)
    {
        d->options[i] = {kSupportedLanguages[i].code, kSupportedLanguages[i].englishName};
    }
    return d;
}

/// The index of @a code in kSupportedLanguages, or 0 (English) when absent.
int languageIndexOrFirst(const std::string& code)
{
    for (std::size_t i = 0; i < kSupportedLanguages.size(); ++i)
    {
        if (code == kSupportedLanguages[i].code)
        {
            return static_cast<int>(i);
        }
    }
    return 0;
}

/// Writes one option and marks the preset Custom (spec §4.2 *Edit*).
template <typename Write>
void setOption(SettingsEditor& editor, Write write)
{
    editor.mutate([&write](Settings& s)
    {
        write(s.display);
        s.display.qualityPreset = QualityPreset::Custom;
    });
}

} // namespace

GraphicsSettingsPage buildGraphicsSettingsPage(UICanvas& canvas, const UITheme& theme,
                                               TextRenderer* text, SettingsEditor& editor)
{
    GraphicsSettingsPage page;

    auto root = makePageRoot(theme, std::size(kRowLabels));
    addRowLabels(*root, kRowLabels, std::size(kRowLabels), theme, text);

    auto preset = makeDropdown(kPresetOptions, theme, text, 0, kRowLabels[0]);
    auto scale  = makeSlider(theme, text, 1, kRowLabels[1], 0.5f, 1.5f, 0.05f, percentText);
    auto antiAlias = makeDropdown(kAntiAliasOptions, theme, text, 2, kRowLabels[2]);
    auto ao        = makeCheckbox(theme, text, 3, kRowLabels[3]);
    auto bloom     = makeCheckbox(theme, text, 4, kRowLabels[4]);
    auto volume    = makeCheckbox(theme, text, 5, kRowLabels[5]);
    auto terrain   = makeDropdown(kDetailOptions, theme, text, 6, kRowLabels[6]);
    auto foliage   = makeDropdown(kDetailOptions, theme, text, 7, kRowLabels[7]);
    auto grass     = makeDropdown(kDetailOptions, theme, text, 8, kRowLabels[8]);
    auto tree      = makeDropdown(kDetailOptions, theme, text, 9, kRowLabels[9]);
    auto vsync     = makeCheckbox(theme, text, 10, kRowLabels[10]);
    auto window    = makeDropdown(kWindowOptions, theme, text, 11, kRowLabels[11]);
    auto language  = makeLanguageDropdown(theme, text, 12, kRowLabels[12]);

    page.preset           = preset.get();
    page.renderScale      = scale.get();
    page.antiAlias        = antiAlias.get();
    page.ambientOcclusion = ao.get();
    page.bloom            = bloom.get();
    page.volumetrics      = volume.get();
    page.terrainDetail    = terrain.get();
    page.foliageDetail    = foliage.get();
    page.grassDetail      = grass.get();
    page.treeDetail       = tree.get();
    page.vsync            = vsync.get();
    page.windowMode       = window.get();
    page.language         = language.get();
    page.root             = root.get();

    SettingsEditor* ed = &editor;
    page.preset->onSelectionChanged.connect([ed](int i)
    {
        const QualityPreset p = kPresets[std::clamp(i, 0, static_cast<int>(std::size(kPresets)) - 1)];
        ed->mutate([p](Settings& s) { selectQualityPreset(s.display, p); });
    });
    page.renderScale->onValueChanged.connect([ed](float v)
    {
        setOption(*ed, [v](DisplaySettings& d) { d.renderScale = v; });
    });
    page.antiAlias->onSelectionChanged.connect([ed](int i)
    {
        const AntiAliasMode m = kAntiAliasModes[std::clamp(i, 0, 4)];
        setOption(*ed, [m](DisplaySettings& d) { d.graphics.antiAlias = m; });
    });
    UICheckbox* aoBox = page.ambientOcclusion;
    aoBox->onClick.connect([ed, aoBox]
    {
        setOption(*ed, [on = aoBox->checked](DisplaySettings& d) { d.graphics.ambientOcclusion = on; });
    });
    UICheckbox* bloomBox = page.bloom;
    bloomBox->onClick.connect([ed, bloomBox]
    {
        setOption(*ed, [on = bloomBox->checked](DisplaySettings& d) { d.graphics.bloom = on; });
    });
    UICheckbox* volumeBox = page.volumetrics;
    volumeBox->onClick.connect([ed, volumeBox]
    {
        setOption(*ed, [on = volumeBox->checked](DisplaySettings& d) { d.graphics.volumetrics = on; });
    });
    auto tier = [](int i) { return static_cast<DetailTier>(std::clamp(i, 0, 2)); };
    page.terrainDetail->onSelectionChanged.connect([ed, tier](int i)
    {
        setOption(*ed, [t = tier(i)](DisplaySettings& d) { d.graphics.terrainDetail = t; });
    });
    page.foliageDetail->onSelectionChanged.connect([ed, tier](int i)
    {
        setOption(*ed, [t = tier(i)](DisplaySettings& d) { d.graphics.foliageDetail = t; });
    });
    page.grassDetail->onSelectionChanged.connect([ed, tier](int i)
    {
        setOption(*ed, [t = tier(i)](DisplaySettings& d) { d.graphics.grassDetail = t; });
    });
    page.treeDetail->onSelectionChanged.connect([ed, tier](int i)
    {
        setOption(*ed, [t = tier(i)](DisplaySettings& d) { d.graphics.treeDetail = t; });
    });
    // Vertical sync and window mode are not part of a preset: no Custom.
    UICheckbox* vsyncBox = page.vsync;
    vsyncBox->onClick.connect([ed, vsyncBox]
    {
        ed->mutate([on = vsyncBox->checked](Settings& s) { s.display.vsync = on; });
    });
    page.windowMode->onSelectionChanged.connect([ed](int i)
    {
        ed->mutate([i](Settings& s) { s.display.fullscreen = (i == 1); });
    });

    page.language->onSelectionChanged.connect([ed](int i)
    {
        const std::size_t at = static_cast<std::size_t>(
            std::clamp(i, 0, static_cast<int>(kSupportedLanguages.size()) - 1));
        ed->mutate([code = std::string(kSupportedLanguages[at].code)](Settings& s)
                   { s.localization.language = code; });
    });

    // Copies pending() into the controls before they draw, every frame.
    // Inside the page's container: it runs only while the page shows.
    root->addChild(std::make_unique<UIFrameHook>([ed, page]()
    {
        const DisplaySettings& d = ed->pending().display;
        page.preset->selectedIndex = indexOf(kPresets, d.qualityPreset);
        page.renderScale->value = std::clamp(d.renderScale, 0.5f, 1.5f);
        page.antiAlias->selectedIndex = indexOf(kAntiAliasModes, d.graphics.antiAlias);
        page.ambientOcclusion->checked = d.graphics.ambientOcclusion;
        page.bloom->checked = d.graphics.bloom;
        page.volumetrics->checked = d.graphics.volumetrics;
        page.terrainDetail->selectedIndex = static_cast<int>(d.graphics.terrainDetail);
        page.foliageDetail->selectedIndex = static_cast<int>(d.graphics.foliageDetail);
        page.grassDetail->selectedIndex = static_cast<int>(d.graphics.grassDetail);
        page.treeDetail->selectedIndex = static_cast<int>(d.graphics.treeDetail);
        page.vsync->checked = d.vsync;
        page.windowMode->selectedIndex = d.fullscreen ? 1 : 0;
        page.language->selectedIndex =
            languageIndexOrFirst(ed->pending().localization.language);
    }));

    // Top to bottom, so Tab walks the rows downwards (3D_E-0784). An open
    // dropdown list needs no help from this order: UISystem draws it last
    // and gives it the next press before anything under it.
    root->addChild(std::move(preset));
    root->addChild(std::move(scale));
    root->addChild(std::move(antiAlias));
    root->addChild(std::move(ao));
    root->addChild(std::move(bloom));
    root->addChild(std::move(volume));
    root->addChild(std::move(terrain));
    root->addChild(std::move(foliage));
    root->addChild(std::move(grass));
    root->addChild(std::move(tree));
    root->addChild(std::move(vsync));
    root->addChild(std::move(window));
    root->addChild(std::move(language));
    canvas.addElement(std::move(root));
    return page;
}

namespace
{

// The player sidebar: the entries of kSettingsCategories that have an engine
// page, in the same order.
enum SettingsCategory : int
{
    kDisplayCategory = 0,
    kAudioCategory,
    kControlsCategory,
    kAccessibilityCategory,
    kCategoryCount,
};

constexpr std::array<const char*, kCategoryCount> playerCategoryKeys()
{
    std::array<const char*, kCategoryCount> keys{};
    std::size_t next = 0;
    for (const SettingsCategoryInfo& category : kSettingsCategories)
    {
        if (category.hasEnginePage)
        {
            keys[next++] = category.key;  // too many pages is a compile error here
        }
    }
    return keys;
}
constexpr std::array<const char*, kCategoryCount> kPlayerCategoryKeys = playerCategoryKeys();
static_assert(kPlayerCategoryKeys.back() != nullptr,
              "SettingsCategory names a page that kSettingsCategories does not list");

using PageRoots = std::array<UIElement*, kCategoryCount>;

void showPage(const PageRoots& roots, int active)
{
    for (int i = 0; i < kCategoryCount; ++i)
    {
        if (roots[static_cast<std::size_t>(i)] != nullptr)
        {
            roots[static_cast<std::size_t>(i)]->visible = (i == active);
        }
    }
}

// Restore defaults resets only the page on show.
void restorePageDefaults(SettingsEditor& editor, int active)
{
    switch (active)
    {
        case kAudioCategory:
            editor.restoreAudioDefaults();
            break;
        case kControlsCategory:
            restoreControlsPageDefaults(editor);
            break;
        case kAccessibilityCategory:
            editor.restoreAccessibilityDefaults();
            break;
        case kDisplayCategory:
        default:
            editor.restoreGraphicsDefaults();
            break;
    }
}

// What one visit to the Settings screen has to remember. It outlives a rebuild
// of the open screen (a language change).
struct SettingsVisit
{
    // The page on show; back to Display whenever Settings closes.
    int activePage = kDisplayCategory;

    // What a close goes back to: the pending edits as they were when the screen
    // opened. Empty while Settings is closed.
    std::optional<SettingsEditor::PendingSnapshot> keepOnClose;

    // The last Apply could not be written to disk, and its changes are still
    // unsaved.
    bool saveFailed = false;
};

} // namespace

void wireSettingsScreen(UISystem& ui, SettingsEditor& editor,
                        const std::filesystem::path& settingsPath)
{
    SettingsEditor* ed = &editor;
    auto visit = std::make_shared<SettingsVisit>();
    ui.setScreenBuilder(GameScreen::Settings,
        [ed, settingsPath, visit](UICanvas& canvas, const UITheme& theme, TextRenderer* text,
                                  UISystem& system)
        {
            UISystem* uiSystem = &system;
            auto roots = std::make_shared<PageRoots>();
            SettingsMenuActions actions;
            actions.apply           = [ed, settingsPath, uiSystem, visit]
            {
                visit->saveFailed = ed->apply(settingsPath) != SaveStatus::Ok;
                if (visit->saveFailed)
                {
                    // The footer tells the player; a toast would sit in the
                    // HUD, which Settings covers.
                    Logger::warning("Settings: could not save " + settingsPath.string()
                                    + "; the changes are dropped when Settings closes.");
                    return;
                }
                // A toast confirms the save in the HUD (3D_E-1059).
                Notification saved;
                saved.title = std::string(tr(SettingsFooterKey::kSaved));
                saved.severity = NotificationSeverity::Success;
                uiSystem->getNotifications().push(saved);
            };
            actions.revert          = [ed] { ed->revert(); };
            actions.restoreDefaults = [ed, visit] { restorePageDefaults(*ed, visit->activePage); };
            // The footer asks every frame. Once nothing is unsaved, the failed
            // save is over, however that came about (the in-editor panel can
            // save or revert too), and a later edit must not bring it back.
            actions.isDirty         = [ed, visit]
            {
                const bool dirty = ed->isDirty();
                visit->saveFailed = visit->saveFailed && dirty;
                return dirty;
            };
            actions.saveFailed      = [visit] { return visit->saveFailed; };
            actions.categories.assign(kPlayerCategoryKeys.begin(), kPlayerCategoryKeys.end());
            actions.activeCategory  = visit->activePage;
            actions.selectCategory  = [visit, roots](int category)
            {
                visit->activePage = category;
                showPage(*roots, category);
            };
            buildSettingsMenu(canvas, theme, text, system, actions);
            (*roots)[kDisplayCategory] = buildGraphicsSettingsPage(canvas, theme, text, *ed).root;
            (*roots)[kAudioCategory]   = buildAudioSettingsPage(canvas, theme, text, *ed).root;
            (*roots)[kControlsCategory] =
                buildControlsSettingsPage(canvas, theme, text, *ed).root;
            (*roots)[kAccessibilityCategory] =
                buildAccessibilitySettingsPage(canvas, theme, text, *ed).root;
            showPage(*roots, visit->activePage);
        });
    // The editor is shared with the in-editor settings panel, so a close drops
    // only the edits made while Settings was open.
    ui.onModalPushed.connect([ed, visit](GameScreen pushed)
    {
        if (pushed == GameScreen::Settings)
        {
            visit->keepOnClose = ed->snapshotPending();
        }
    });
    auto closeSettings = [ed, visit]
    {
        // Not only when dirty: a rebind can change the input map alone.
        if (visit->keepOnClose)
        {
            ed->restorePending(*visit->keepOnClose);
        }
        *visit = SettingsVisit{};
    };
    ui.onModalPopped.connect([closeSettings](GameScreen popped)
    {
        if (popped == GameScreen::Settings)
        {
            closeSettings();
        }
    });
    // Changing the root screen drops any open modal without a pop.
    ui.onRootScreenChanged.connect([closeSettings](GameScreen)
    {
        closeSettings();
    });
}

std::vector<std::string_view> settingsPageKeys()
{
    std::vector<std::string_view> keys(std::begin(kRowLabels), std::end(kRowLabels));
    keys.insert(keys.end(), std::begin(kPresetOptions), std::end(kPresetOptions));
    keys.insert(keys.end(), std::begin(kAntiAliasOptions), std::end(kAntiAliasOptions));
    keys.insert(keys.end(), std::begin(kDetailOptions), std::end(kDetailOptions));
    keys.insert(keys.end(), std::begin(kWindowOptions), std::end(kWindowOptions));
    keys.insert(keys.end(), SettingsFooterKey::kAll.begin(), SettingsFooterKey::kAll.end());
    keys.insert(keys.end(), kPlayerCategoryKeys.begin(), kPlayerCategoryKeys.end());
    for (const auto& pageKeys : {audioSettingsPageKeys(), controlsSettingsPageKeys(),
                                 accessibilitySettingsPageKeys()})
    {
        keys.insert(keys.end(), pageKeys.begin(), pageKeys.end());
    }
    return keys;
}

} // namespace Vestige
