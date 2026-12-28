// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ui_system_screen_stack.cpp
/// @brief Slice 12.2 coverage for the `UISystem` screen stack, signal
///        emission, `applyIntent` routing, `setScreenBuilder` override,
///        and `menu_prefabs` onClick wiring. Tests run without a GL
///        context — `UISystem` is constructed but not `initialize()`d,
///        so the sprite batch is inert and only the CPU-side state
///        machinery is exercised.

#include <gtest/gtest.h>

#include "core/engine.h"
#include "localization/localization_service.h"
#include "systems/ui_system.h"
#include "ui/game_screen.h"
#include "ui/menu_prefabs.h"
#include "ui/ui_button.h"
#include "ui/ui_canvas.h"
#include "ui/ui_label.h"
#include "ui/ui_theme.h"

#include <GLFW/glfw3.h>

#include <memory>
#include <string>
#include <vector>

using namespace Vestige;

// /test-audit 2026-05-17 Ts19-D3: the trio
// `UISystem sys; UICanvas canvas; UITheme theme = UITheme::defaultTheme();`
// appeared in 6 of the MenuPrefabs tests below. Centralised here as a
// fixture so a change to the trio (e.g. a new common configuration
// option) lands in one place. UITheme inspection tests in
// test_ui_widgets.cpp / test_ui_theme_accessibility.cpp keep their
// inline `UITheme::defaultTheme()` calls because they test theme
// properties themselves — a fixture would obscure intent there.
//
// The `UISystemScreenStackTest` fixture above it covers the other set
// of tests in this file that each spun up a `UISystem sys;` on the
// stack — same dedup motivation, narrower scope (no canvas/theme).
class UISystemScreenStackTest : public ::testing::Test
{
protected:
    UISystem sys;
};

// Phase 10 Localization L4 — menu_prefabs labels resolve through the free
// tr(), which needs a LocalizationService registered on an Engine's
// SystemRegistry to map keys to text. Register + initialize an English service
// in SetUp so the intent-wiring lookups below find buttons by their English
// label ("New Walkthrough", "Settings") rather than the raw "ui.menu.*" key.
class MenuPrefabsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto* loc = m_engine.getSystemRegistry().registerSystem<LocalizationService>();
        loc->setLocalizationDir(VESTIGE_LOCALIZATION_DIR);
        ASSERT_TRUE(loc->initialize(m_engine)); // loads en.json, captures tr()'s engine
    }

    Engine   m_engine; // hosts the LocalizationService the free tr() resolves through
    UISystem sys;
    UICanvas canvas;
    UITheme  theme = UITheme::defaultTheme();
};

namespace
{

// Locates the first UIButton with a label matching @a label inside @a canvas.
// Returns nullptr if none is found. Slice 12.2 wires menu-prefab buttons by
// label, so tests look up by label rather than relying on ordering.
UIButton* findButtonByLabel(UICanvas& canvas, const std::string& label)
{
    for (size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        auto* el = canvas.getElementAt(i);
        if (auto* btn = dynamic_cast<UIButton*>(el))
        {
            if (btn->label == label)
            {
                return btn;
            }
        }
    }
    return nullptr;
}

} // namespace

// -- Defaults ---------------------------------------------------------------

TEST_F(UISystemScreenStackTest, DefaultRootIsNone)
{
    EXPECT_EQ(sys.getRootScreen(), GameScreen::None);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
    EXPECT_EQ(sys.getCurrentScreen(), GameScreen::None);
    EXPECT_FALSE(sys.isModalCapture());
}

// -- setRootScreen ----------------------------------------------------------

TEST_F(UISystemScreenStackTest, SetRootScreenEmitsSignal)
{
    std::vector<GameScreen> observed;
    sys.onRootScreenChanged.connect([&](GameScreen s) { observed.push_back(s); });

    sys.setRootScreen(GameScreen::MainMenu);
    ASSERT_EQ(observed.size(), 1u);
    EXPECT_EQ(observed[0], GameScreen::MainMenu);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);
}

TEST_F(UISystemScreenStackTest, SetRootScreenRebuildsCanvas)
{
    EXPECT_EQ(sys.getCanvas().getElementCount(), 0u);

    sys.setRootScreen(GameScreen::MainMenu);
    // MainMenu prefab populates >10 elements (chrome + wordmark + 5 buttons +
    // continue card + footer). Loose lower bound catches a silent no-op.
    EXPECT_GT(sys.getCanvas().getElementCount(), 10u);

    // Switching screen clears + rebuilds — count changes, capture drops.
    sys.setRootScreen(GameScreen::None);
    EXPECT_EQ(sys.getCanvas().getElementCount(), 0u);
    EXPECT_FALSE(sys.isModalCapture());
}

TEST_F(UISystemScreenStackTest, SetRootScreenClearsModalStack)
{
    sys.setRootScreen(GameScreen::MainMenu);
    sys.pushModalScreen(GameScreen::Settings);
    ASSERT_EQ(sys.getTopModalScreen(), GameScreen::Settings);
    ASSERT_TRUE(sys.isModalCapture());

    sys.setRootScreen(GameScreen::Playing);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
    EXPECT_EQ(sys.getModalCanvas().getElementCount(), 0u);
    EXPECT_FALSE(sys.isModalCapture());
}

// -- pushModalScreen / popModalScreen ---------------------------------------

TEST_F(UISystemScreenStackTest, PushModalEmitsSignalAndSetsCapture)
{
    sys.setRootScreen(GameScreen::MainMenu);

    std::vector<GameScreen> pushed;
    sys.onModalPushed.connect([&](GameScreen s) { pushed.push_back(s); });

    sys.pushModalScreen(GameScreen::Settings);
    ASSERT_EQ(pushed.size(), 1u);
    EXPECT_EQ(pushed[0], GameScreen::Settings);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::Settings);
    EXPECT_EQ(sys.getCurrentScreen(), GameScreen::Settings);
    EXPECT_TRUE(sys.isModalCapture());
    EXPECT_GT(sys.getModalCanvas().getElementCount(), 0u);
}

TEST_F(UISystemScreenStackTest, PopModalEmitsSignalAndClearsCapture)
{
    sys.setRootScreen(GameScreen::MainMenu);
    sys.pushModalScreen(GameScreen::Settings);

    std::vector<GameScreen> popped;
    sys.onModalPopped.connect([&](GameScreen s) { popped.push_back(s); });

    sys.popModalScreen();
    ASSERT_EQ(popped.size(), 1u);
    EXPECT_EQ(popped[0], GameScreen::Settings);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
    EXPECT_EQ(sys.getCurrentScreen(), GameScreen::MainMenu);
    EXPECT_FALSE(sys.isModalCapture());
    EXPECT_EQ(sys.getModalCanvas().getElementCount(), 0u);
}

TEST_F(UISystemScreenStackTest, PopOnEmptyStackIsNoop)
{
    sys.setRootScreen(GameScreen::MainMenu);

    bool fired = false;
    sys.onModalPopped.connect([&](GameScreen) { fired = true; });

    sys.popModalScreen();
    EXPECT_FALSE(fired);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
}

// -- applyIntent routing ----------------------------------------------------

TEST_F(UISystemScreenStackTest, ApplyIntentPlayingPauseGoesToPaused)
{
    sys.setRootScreen(GameScreen::Playing);
    sys.applyIntent(GameScreenIntent::Pause);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Paused);
}

TEST_F(UISystemScreenStackTest, ApplyIntentPausedResumeGoesToPlaying)
{
    sys.setRootScreen(GameScreen::Paused);
    sys.applyIntent(GameScreenIntent::Resume);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Playing);
}

TEST_F(UISystemScreenStackTest, ApplyIntentOpenSettingsPushesModal)
{
    sys.setRootScreen(GameScreen::MainMenu);

    bool rootChanged = false;
    sys.onRootScreenChanged.connect([&](GameScreen) { rootChanged = true; });

    sys.applyIntent(GameScreenIntent::OpenSettings);
    // Root stays MainMenu; a Settings modal stacks on top.
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::Settings);
    EXPECT_EQ(sys.getCurrentScreen(), GameScreen::Settings);
    EXPECT_FALSE(rootChanged) << "OpenSettings must not change the root";
    EXPECT_TRUE(sys.isModalCapture());
}

TEST_F(UISystemScreenStackTest, ApplyIntentCloseSettingsPopsModalPreservingRoot)
{
    // Opening Settings from Paused, then closing, must land back on Paused
    // — not MainMenu (the pure-function fallback). This is the key
    // reason UISystem owns a modal stack on top of the pure state machine.
    sys.setRootScreen(GameScreen::Paused);
    sys.applyIntent(GameScreenIntent::OpenSettings);
    ASSERT_EQ(sys.getCurrentScreen(), GameScreen::Settings);

    sys.applyIntent(GameScreenIntent::CloseSettings);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Paused);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
    EXPECT_EQ(sys.getCurrentScreen(), GameScreen::Paused);
    EXPECT_FALSE(sys.isModalCapture());
}

TEST_F(UISystemScreenStackTest, ApplyIntentRejectedIntentIsNoop)
{
    // Firing Resume while Playing is invalid per the pure state machine.
    // applyIntent must not emit signals or mutate state.
    sys.setRootScreen(GameScreen::Playing);

    int rootSignalCount = 0;
    sys.onRootScreenChanged.connect([&](GameScreen) { ++rootSignalCount; });
    int modalSignalCount = 0;
    sys.onModalPushed.connect([&](GameScreen) { ++modalSignalCount; });

    sys.applyIntent(GameScreenIntent::Resume);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Playing);
    EXPECT_EQ(rootSignalCount, 0);
    EXPECT_EQ(modalSignalCount, 0);
}

TEST_F(UISystemScreenStackTest, ApplyIntentPlayingQuitToMainSwapsRoot)
{
    sys.setRootScreen(GameScreen::Playing);
    sys.applyIntent(GameScreenIntent::QuitToMain);
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);
}

// -- setScreenBuilder override ---------------------------------------------

TEST_F(UISystemScreenStackTest, SetScreenBuilderOverridesDefault)
{
    // A custom builder for Paused should be invoked instead of the default
    // buildPauseMenu prefab. The canvas it produces must match what the
    // custom builder put there (a single label), not the pause prefab's
    // ~20-element panel.
    int callCount = 0;
    sys.setScreenBuilder(GameScreen::Paused,
        [&](UICanvas& canvas, const UITheme&, TextRenderer*, UISystem&)
        {
            ++callCount;
            // Minimal placeholder content — just needs to be non-empty so
            // the canvas can be distinguished from the default prefab.
            canvas.clear();
            // Sentinel element: single panel. The default pause prefab
            // adds dozens — count mismatch proves the override ran.
        });

    sys.setRootScreen(GameScreen::Paused);
    EXPECT_EQ(callCount, 1);
    // Override produced zero elements (it only cleared). Default prefab
    // would have produced >10 — this asserts the override actually ran.
    EXPECT_EQ(sys.getCanvas().getElementCount(), 0u);
}

TEST_F(UISystemScreenStackTest, SetScreenBuilderEmptyClearsOverride)
{
    int customCalls = 0;
    sys.setScreenBuilder(GameScreen::Paused,
        [&](UICanvas&, const UITheme&, TextRenderer*, UISystem&) { ++customCalls; });

    // Clearing with an empty callable restores the built-in default.
    sys.setScreenBuilder(GameScreen::Paused, {});
    sys.setRootScreen(GameScreen::Paused);
    EXPECT_EQ(customCalls, 0);
    EXPECT_GT(sys.getCanvas().getElementCount(), 10u)
        << "Default buildPauseMenu should have run after clearing override";
}

// -- menu_prefabs signal wiring --------------------------------------------

TEST_F(MenuPrefabsTest, MainMenuButtonsFireIntentsViaUISystem)
{
    buildMainMenu(canvas, theme, /*textRenderer=*/nullptr, sys);

    // Sanity: setting the root to None first so we can observe MainMenu →
    // Loading (NewWalkthrough intent) transitions via the button click.
    // The build above is a fresh canvas — it doesn't affect sys state.
    sys.setRootScreen(GameScreen::MainMenu);
    ASSERT_EQ(sys.getRootScreen(), GameScreen::MainMenu);

    auto* newWalk = findButtonByLabel(canvas, "New Walkthrough");
    ASSERT_NE(newWalk, nullptr);
    EXPECT_TRUE(newWalk->interactive);
    newWalk->onClick.emit();
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Loading);
}

TEST_F(MenuPrefabsTest, MainMenuSettingsButtonOpensModal)
{
    buildMainMenu(canvas, theme, nullptr, sys);

    sys.setRootScreen(GameScreen::MainMenu);
    auto* settingsBtn = findButtonByLabel(canvas, "Settings");
    ASSERT_NE(settingsBtn, nullptr);

    settingsBtn->onClick.emit();
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::Settings);
}

TEST_F(MenuPrefabsTest, ClosingSettingsGivesTheFocusBackToItsButton)
{
    for (const GameScreen root : {GameScreen::MainMenu, GameScreen::Paused})
    {
        for (const bool rebuiltMeanwhile : {false, true})
        {
            SCOPED_TRACE(std::string(gameScreenLabel(root))
                         + (rebuiltMeanwhile ? ", rebuilt meanwhile" : ""));
            sys.setRootScreen(root);
            UIButton* settings = findButtonByLabel(sys.getCanvas(), "Settings");
            ASSERT_NE(settings, nullptr);
            sys.setFocusedElement(settings);
            sys.handleKey(GLFW_KEY_ENTER, 0);
            ASSERT_EQ(sys.getTopModalScreen(), GameScreen::Settings);
            EXPECT_EQ(sys.getFocusedElement(), nullptr);
            if (rebuiltMeanwhile)
            {
                sys.markTextStale();  // a new language, chosen there
                sys.update(0.016f);
            }

            sys.applyIntent(GameScreenIntent::CloseSettings);
            settings = findButtonByLabel(sys.getCanvas(), "Settings");
            ASSERT_NE(sys.getFocusedElement(), nullptr);
            EXPECT_EQ(sys.getFocusedElement(), settings);
            EXPECT_TRUE(settings->focused);
        }
    }
}

TEST_F(MenuPrefabsTest, PauseMenuResumeButtonFiresResume)
{
    buildPauseMenu(canvas, theme, nullptr, sys);

    sys.setRootScreen(GameScreen::Paused);
    auto* resumeBtn = findButtonByLabel(canvas, "Resume");
    ASSERT_NE(resumeBtn, nullptr);

    resumeBtn->onClick.emit();
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Playing);
}

TEST_F(MenuPrefabsTest, PauseMenuQuitToMainFiresQuitToMain)
{
    buildPauseMenu(canvas, theme, nullptr, sys);

    sys.setRootScreen(GameScreen::Paused);
    auto* quitBtn = findButtonByLabel(canvas, "Quit to Main Menu");
    ASSERT_NE(quitBtn, nullptr);

    quitBtn->onClick.emit();
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);
}

TEST_F(MenuPrefabsTest, SettingsCloseButtonFiresCloseSettings)
{
    buildSettingsMenu(canvas, theme, nullptr, sys);

    // Stage a scenario: Paused → OpenSettings modal. Then fire the close
    // button on a freshly-built settings canvas and verify the modal pops.
    sys.setRootScreen(GameScreen::Paused);
    sys.applyIntent(GameScreenIntent::OpenSettings);
    ASSERT_EQ(sys.getCurrentScreen(), GameScreen::Settings);

    auto* closeBtn = findButtonByLabel(canvas, "ESC  CLOSE");
    ASSERT_NE(closeBtn, nullptr);

    closeBtn->onClick.emit();
    EXPECT_EQ(sys.getRootScreen(), GameScreen::Paused);
    EXPECT_EQ(sys.getTopModalScreen(), GameScreen::None);
}

TEST_F(MenuPrefabsTest, LegacyOverloadConnectsNoSignals)
{
    // The 3-arg buildMainMenu must not connect any `onClick` slots —
    // preserves Phase 9C behaviour for games / tests that wire their own
    // signals. `UIButton::interactive` defaults to true in the widget
    // constructor (drives hit-test + hover visuals), so the guard is on
    // the signal-slot count rather than the interactive flag.
    buildMainMenu(canvas, theme, nullptr);

    for (size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        auto* el = canvas.getElementAt(i);
        if (auto* btn = dynamic_cast<UIButton*>(el))
        {
            EXPECT_EQ(btn->onClick.getSlotCount(), 0u)
                << "Legacy 3-arg overload should not wire " << btn->label;
        }
    }
}

// ---------------------------------------------------------------------------
// 3D_E-0024 INV-3 — a language change rebuilds the open screens on the next
// update, not in the handler, and fires no screen-change signal.
// ---------------------------------------------------------------------------

TEST_F(UISystemScreenStackTest, MarkTextStaleRebuildsOpenScreensOnNextUpdate)
{
    int rootBuilds  = 0;
    int modalBuilds = 0;
    sys.setScreenBuilder(GameScreen::MainMenu,
        [&](UICanvas&, const UITheme&, TextRenderer*, UISystem&) { ++rootBuilds; });
    sys.setScreenBuilder(GameScreen::Settings,
        [&](UICanvas&, const UITheme&, TextRenderer*, UISystem&) { ++modalBuilds; });
    sys.setRootScreen(GameScreen::MainMenu);
    sys.pushModalScreen(GameScreen::Settings);
    ASSERT_EQ(rootBuilds, 1);
    ASSERT_EQ(modalBuilds, 1);

    int signals = 0;
    sys.onRootScreenChanged.connect([&](GameScreen) { ++signals; });
    sys.onModalPushed.connect([&](GameScreen) { ++signals; });
    sys.onModalPopped.connect([&](GameScreen) { ++signals; });

    sys.markTextStale();
    EXPECT_EQ(rootBuilds, 1) << "the handler rebuilt synchronously";
    EXPECT_EQ(modalBuilds, 1);

    sys.update(0.016f);
    EXPECT_EQ(rootBuilds, 2);
    EXPECT_EQ(modalBuilds, 2);
    EXPECT_EQ(signals, 0) << "a language rebuild emitted a screen-change signal";
    EXPECT_EQ(sys.getRootScreen(), GameScreen::MainMenu);

    sys.update(0.016f);
    EXPECT_EQ(rootBuilds, 2) << "the rebuild repeated without a new language change";
}

TEST_F(UISystemScreenStackTest, AnOpenScreenTakesTheHighContrastColours_1622)
{
    sys.setScreenBuilder(GameScreen::Playing,
        [](UICanvas& c, const UITheme& theme, TextRenderer*, UISystem&)
        {
            auto label = std::make_unique<UILabel>();
            label->color = theme.textSecondary;
            c.addElement(std::move(label));
        });
    sys.setRootScreen(GameScreen::Playing);
    const auto shown = [this]
    { return dynamic_cast<UILabel*>(sys.getCanvas().getElementAt(0))->color; };
    const glm::vec3 normal = shown();

    sys.setHighContrastMode(true);
    sys.update(0.016f);
    EXPECT_EQ(shown(), sys.getTheme().textSecondary);
    EXPECT_NE(shown(), normal);

    sys.applyAccessibilityBatch(sys.getScalePreset(), false, false);  // as Settings does
    sys.update(0.016f);
    EXPECT_EQ(shown(), normal);
}

TEST_F(UISystemScreenStackTest, ARebuildKeepsOrAnnouncesAGamesOwnElements_1622)
{
    std::vector<GameScreen> rebuilt;
    sys.onScreenRebuilt.connect([&](GameScreen screen) { rebuilt.push_back(screen); });

    // No builder: nothing would put the element back, so it stays.
    sys.getCanvas().addElement(std::make_unique<UILabel>());
    sys.markTextStale();
    sys.update(0.016f);
    EXPECT_EQ(sys.getCanvas().getElementCount(), 1u);
    EXPECT_TRUE(rebuilt.empty());

    // With one, the game is told that its elements are gone.
    sys.setRootScreen(GameScreen::Playing);
    ASSERT_TRUE(rebuilt.empty()) << "a new screen is not a rebuilt one";
    sys.markTextStale();
    sys.update(0.016f);
    EXPECT_EQ(rebuilt, std::vector<GameScreen>{GameScreen::Playing});
}
