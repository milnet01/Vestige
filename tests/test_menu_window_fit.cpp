// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_menu_window_fit.cpp
/// @brief 3D_E-1623, 3D_E-1624 — the main, pause and Settings menus lay out at
///        every interface scale and fit every window: no button covers
///        another, each is inside the window, and a click lands on what is
///        drawn under it.

#include "gl_test_fixture.h"
#include "lsan_guard.h"

#include "core/engine.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "core/world_clock.h"
#include "localization/localization_service.h"
#include "renderer/camera.h"
#include "renderer/text_renderer.h"
#include "systems/ui_system.h"
#include "ui/graphics_settings_page.h"
#include "ui/menu_prefabs.h"
#include "ui/subtitle.h"
#include "ui/ui_button.h"
#include "ui/ui_canvas.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_design_canvas.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_fps_counter.h"
#include "ui/ui_interaction_prompt.h"
#include "ui/ui_label.h"
#include "ui/ui_panel.h"
#include "ui/ui_slider.h"
#include "ui/ui_text_backing.h"
#include "ui/ui_theme.h"
#include "ui/ui_world_label.h"

#include <GLFW/glfw3.h>
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

struct WindowSize
{
    int width;
    int height;
};

// Both sides of 16:9, and smaller and larger than the design canvas.
constexpr WindowSize kWindows[] = {{800, 600},   {1024, 768},  {1280, 720},  {1280, 800},
                                   {1366, 768},  {1920, 1080}, {2560, 1080}, {3840, 2160}};
constexpr UIScalePreset kScales[] = {UIScalePreset::X1_0, UIScalePreset::X1_25,
                                     UIScalePreset::X1_5, UIScalePreset::X2_0};

constexpr const char* kSettingsPages[] = {
    "ui.settings.category.display", "ui.settings.category.audio", "ui.settings.category.controls",
    "ui.settings.category.accessibility"};

struct NamedButton
{
    UIButton* button;
    glm::vec2 topLeft;
    glm::vec2 size;
};

void collectButtons(UIElement& element, const glm::vec2& parent, std::vector<NamedButton>& out)
{
    const glm::vec2 at = parent + element.position;
    if (auto* button = dynamic_cast<UIButton*>(&element))
    {
        out.push_back({button, at, {button->size.x, button->drawnHeight()}});
    }
    for (std::size_t i = 0; i < element.getChildCount(); ++i)
    {
        collectButtons(*element.getChildAt(i), at, out);
    }
}

std::vector<NamedButton> buttonsOf(UICanvas& canvas)
{
    std::vector<NamedButton> out;
    for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        collectButtons(*canvas.getElementAt(i), glm::vec2(0.0f), out);
    }
    return out;
}

void expectNoOverlap(UICanvas& canvas, const char* screen, float scale)
{
    const std::vector<NamedButton> buttons = buttonsOf(canvas);
    ASSERT_FALSE(buttons.empty());
    for (std::size_t i = 0; i < buttons.size(); ++i)
    {
        for (std::size_t j = i + 1; j < buttons.size(); ++j)
        {
            const NamedButton& a = buttons[i];
            const NamedButton& b = buttons[j];
            const bool apart = a.topLeft.x + a.size.x <= b.topLeft.x + 0.01f
                            || b.topLeft.x + b.size.x <= a.topLeft.x + 0.01f
                            || a.topLeft.y + a.size.y <= b.topLeft.y + 0.01f
                            || b.topLeft.y + b.size.y <= a.topLeft.y + 0.01f;
            EXPECT_TRUE(apart) << screen << " at " << scale << "x: \"" << a.button->label
                               << "\" and \"" << b.button->label << "\" overlap";
        }
    }
}

} // namespace

TEST(MenuWindowFit, ButtonsNeverOverlapAtAnyScale_1623)
{
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f, 3.4f})
    {
        const UITheme theme = UITheme::defaultTheme().withScale(scale);
        UISystem ui;
        UICanvas mainMenu;
        buildMainMenu(mainMenu, theme, nullptr, ui);
        expectNoOverlap(mainMenu, "main menu", scale);
        UICanvas pause;
        buildPauseMenu(pause, theme, nullptr, ui);
        expectNoOverlap(pause, "pause menu", scale);
        UICanvas settings;
        SettingsMenuActions actions;
        actions.categories = {"ui.settings.category.display", "ui.settings.category.audio",
                              "ui.settings.category.controls",
                              "ui.settings.category.accessibility"};
        buildSettingsMenu(settings, theme, nullptr, ui, actions);
        expectNoOverlap(settings, "settings", scale);
    }
}

namespace
{

/// The menus as the game shows them: real text, drawn once so that every
/// widget has the height it is drawn at.
class MenuWindowFitGl : public Vestige::Test::GLTestFixture
{
protected:
    static void SetUpTestSuite()
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // every test skips itself
        }
        s_text = std::make_unique<TextRenderer>();
        ASSERT_TRUE(s_text->initialize(std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf",
                                       std::string(VESTIGE_FONT_DIR) + "/..", 48));
    }
    static void TearDownTestSuite() { s_text.reset(); }

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped() || HasFatalFailure())
        {
            return;
        }
        m_ui = std::make_unique<UISystem>();
        ASSERT_TRUE(m_ui->getSpriteBatchRenderer().initialize(std::string(VESTIGE_FONT_DIR)
                                                              + "/.."));
        m_ui->setTextRenderer(s_text.get());
        wireSettingsScreen(*m_ui, m_editor, std::filesystem::path("unused-settings.json"));
    }

    void show(GameScreen screen, UIScalePreset scale)
    {
        if (m_ui->getTopModalScreen() != GameScreen::None)
        {
            m_ui->popModalScreen();
        }
        m_ui->setScalePreset(scale);
        m_ui->update(0.0f);
        if (screen == GameScreen::Settings)
        {
            m_ui->setRootScreen(GameScreen::Paused);
            m_ui->pushModalScreen(screen);
        }
        else
        {
            m_ui->setRootScreen(screen);
        }
    }

    UICanvas& activeCanvas()
    {
        return m_ui->getTopModalScreen() != GameScreen::None ? m_ui->getModalCanvas()
                                                             : m_ui->getCanvas();
    }

    /// Draws one frame and returns its pixels, bottom row first.
    std::vector<unsigned char> render(const WindowSize& window, float background = 0.0f)
    {
        GLuint tex = 0;
        GLuint fbo = 0;
        glCreateTextures(GL_TEXTURE_2D, 1, &tex);
        glTextureStorage2D(tex, 1, GL_RGBA8, window.width, window.height);
        glCreateFramebuffers(1, &fbo);
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, window.width, window.height);
        glClearColor(background, background, background, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        {
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
            m_ui->renderUI(window.width, window.height);
        }
        std::vector<unsigned char> pixels(static_cast<std::size_t>(window.width)
                                          * static_cast<std::size_t>(window.height) * 4);
        glReadPixels(0, 0, window.width, window.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        return pixels;
    }

    UIButton* findButton(const char* key)
    {
        const std::string label(tr(key));
        for (const NamedButton& b : buttonsOf(activeCanvas()))
        {
            if (b.button->label == label)
            {
                return b.button;
            }
        }
        return nullptr;
    }

    /// Opens the Settings page whose sidebar button says @a key, by keyboard.
    void openSettingsPage(const char* key)
    {
        for (const NamedButton& b : buttonsOf(activeCanvas()))
        {
            if (b.button->accessible().label == tr(key))
            {
                m_ui->setFocusedElement(b.button);
                m_ui->handleKey(GLFW_KEY_ENTER, 0);
                return;
            }
        }
        FAIL() << "no page " << key;
    }

    /// The window rows (top, bottom) on which a press in the middle of
    /// @a button's width reaches it; top > bottom when none does.
    std::pair<int, int> pressableRows(const UIButton& button, const WindowSize& window)
    {
        const UIDesignMapping mapping = UIDesignMapping::forWindow(window.width, window.height);
        const float x = mapping.toWindow({button.position.x + button.size.x * 0.5f, 0.0f}).x;
        std::pair<int, int> rows{window.height, -1};
        if (x < 0.0f || x >= static_cast<float>(window.width))
        {
            return rows;
        }
        for (int y = 0; y < window.height; ++y)
        {
            glm::vec2 absPos{0.0f};
            const glm::vec2 point = mapping.toCanvas({x, static_cast<float>(y)});
            if (activeCanvas().findInteractiveAt(point, kDesignCanvasWidth, kDesignCanvasHeight,
                                                 absPos) == &button)
            {
                rows.first = std::min(rows.first, y);
                rows.second = std::max(rows.second, y);
            }
        }
        return rows;
    }

    SettingsEditor m_editor{Settings{}, {}};
    std::unique_ptr<UISystem> m_ui;
    static inline std::unique_ptr<TextRenderer> s_text;
};

} // namespace

// The Quit button used to cover the lower part of Settings at 2x.
TEST_F(MenuWindowFitGl, AClickAnywhereOnSettingsOpensSettings_1623)
{
    for (const WindowSize& window : {WindowSize{1920, 1080}, WindowSize{1280, 720}})
    {
        for (const UIScalePreset scale : kScales)
        {
            SCOPED_TRACE(testing::Message() << window.width << "x" << window.height << " at "
                                            << scaleFactorOf(scale) << "x");
            show(GameScreen::MainMenu, scale);
            render(window);
            UIButton* settings = findButton("ui.menu.settings");
            ASSERT_NE(settings, nullptr);
            const UIDesignMapping mapping =
                UIDesignMapping::forWindow(window.width, window.height);
            const glm::vec2 topLeft = mapping.toWindow(settings->position);
            const float height = settings->drawnHeight() * mapping.scale;
            for (const float part : {0.1f, 0.5f, 0.9f})
            {
                const glm::vec2 at = topLeft + glm::vec2(20.0f, height * part);
                EXPECT_TRUE(m_ui->handleMousePress(at, window.width, window.height));
                ASSERT_EQ(m_ui->getRootScreen(), GameScreen::MainMenu) << "the click left the menu";
                ASSERT_EQ(m_ui->getTopModalScreen(), GameScreen::Settings) << "at " << part;
                m_ui->popModalScreen();
                render(window);
                settings = findButton("ui.menu.settings");
                ASSERT_NE(settings, nullptr);
            }
        }
    }
}

// Keyboard focus walks every button; each must then be on show inside the
// window and take a click over its whole height.
TEST_F(MenuWindowFitGl, EveryButtonIsInsideTheWindowAndTakesClicks_1624)
{
    for (const GameScreen screen :
         {GameScreen::MainMenu, GameScreen::Paused, GameScreen::Settings})
    {
        for (const WindowSize& window : kWindows)
        {
            for (const UIScalePreset scale : kScales)
            {
                show(screen, scale);
                render(window);
                for (const NamedButton& b : buttonsOf(activeCanvas()))
                {
                    b.button->disabled = false;  // Tab steps over a disabled one
                }
                m_ui->setFocusedElement(nullptr);
                m_ui->handleKey(GLFW_KEY_TAB, 0);
                UIElement* first = m_ui->getFocusedElement();
                ASSERT_NE(first, nullptr);
                int checked = 0;
                UIElement* focused = first;
                do
                {
                    if (const auto* button = dynamic_cast<const UIButton*>(focused))
                    {
                        const auto [top, bottom] = pressableRows(*button, window);
                        const float drawn = button->drawnHeight()
                            * UIDesignMapping::forWindow(window.width, window.height).scale;
                        EXPECT_GE(static_cast<float>(bottom - top + 1), drawn - 2.0f)
                            << gameScreenLabel(screen) << " in " << window.width << "x"
                            << window.height << " at " << scaleFactorOf(scale) << "x: \""
                            << button->label << "\" shows on rows " << top << " to " << bottom;
                        ++checked;
                    }
                    m_ui->handleKey(GLFW_KEY_TAB, 0);
                    focused = m_ui->getFocusedElement();
                } while (focused != nullptr && focused != first);
                EXPECT_GE(checked, 3);
            }
        }
    }
}

// Drawing and clicking share one mapping: a panel's drawn edges are where
// clicks on it start and stop, bars at the side included.
TEST_F(MenuWindowFitGl, AClickLandsOnWhatIsDrawnThere_1624)
{
    int presses = 0;
    m_ui->setScreenBuilder(GameScreen::MainMenu,
        [&presses](UICanvas& canvas, const UITheme&, TextRenderer*, UISystem&)
        {
            auto panel = std::make_unique<UIPanel>();
            panel->position = {600.0f, 300.0f};
            panel->size = {480.0f, 240.0f};
            panel->backgroundColor = glm::vec4(1.0f);
            panel->interactive = true;
            panel->onClick.connect([&presses]() { ++presses; });
            canvas.addElement(std::move(panel));
        });
    for (const WindowSize& window : kWindows)
    {
        SCOPED_TRACE(testing::Message() << window.width << "x" << window.height);
        m_ui->setRootScreen(GameScreen::MainMenu);
        const std::vector<unsigned char> pixels = render(window);
        const float canvasScale = std::min(static_cast<float>(window.width) / 1920.0f,
                                           static_cast<float>(window.height) / 1080.0f);
        const glm::vec2 windowSize(window.width, window.height);
        const glm::vec2 corner = (windowSize - glm::vec2(1920.0f, 1080.0f) * canvasScale) * 0.5f;
        const glm::vec2 topLeft = corner + glm::vec2(600.0f, 300.0f) * canvasScale;
        const glm::vec2 bottomRight = topLeft + glm::vec2(480.0f, 240.0f) * canvasScale;
        const auto expectAt = [&](const glm::vec2& point, bool inside)
        {
            const auto x = static_cast<std::size_t>(point.x);
            const auto row = static_cast<std::size_t>(window.height - 1 - static_cast<int>(point.y));
            const std::size_t i = (row * static_cast<std::size_t>(window.width) + x) * 4;
            EXPECT_EQ(pixels[i] > 127, inside) << "drawn at " << point.x << "," << point.y;
            presses = 0;
            m_ui->handleMousePress(point, window.width, window.height);
            EXPECT_EQ(presses == 1, inside) << "clicked at " << point.x << "," << point.y;
        };
        expectAt(topLeft + 3.0f, true);
        expectAt(bottomRight - 3.0f, true);
        expectAt(topLeft - 3.0f, false);
        expectAt(bottomRight + 3.0f, false);
    }
}

// A line one canvas pixel thick is thinner than a pixel in a small window, and
// used to vanish wherever it fell between two rows of pixels.
TEST_F(MenuWindowFitGl, ThinLinesShowInASmallWindow_1624)
{
    static constexpr int kLines = 12;
    static constexpr float kFirst = 100.0f;
    static constexpr float kApart = 40.5f;
    m_ui->setScreenBuilder(GameScreen::MainMenu,
        [](UICanvas& canvas, const UITheme&, TextRenderer*, UISystem&)
        {
            for (int i = 0; i < kLines; ++i)
            {
                auto line = std::make_unique<UIPanel>();
                line->position = {600.0f, kFirst + kApart * static_cast<float>(i)};
                line->size = {480.0f, 1.0f};
                line->backgroundColor = glm::vec4(1.0f);
                canvas.addElement(std::move(line));
            }
        });
    m_ui->setRootScreen(GameScreen::MainMenu);
    for (const WindowSize& window : {WindowSize{1280, 720}, WindowSize{800, 600}})
    {
        const std::vector<unsigned char> pixels = render(window);
        const auto column = static_cast<std::size_t>(window.width / 2 - 20);
        int lit = 0;
        for (std::size_t row = 0; row < static_cast<std::size_t>(window.height); ++row)
        {
            const std::size_t i = (row * static_cast<std::size_t>(window.width) + column) * 4;
            lit += pixels[i] > 127 ? 1 : 0;
        }
        EXPECT_GE(lit, kLines) << window.width << "x" << window.height;
    }
}

// Text keeps its 1080p size in a smaller window, and the footer's text grows
// with the interface scale like the rest.
TEST_F(MenuWindowFitGl, TextIsNeverSmallerThanAt1080p_1624)
{
    const auto headerTextHeight = [this](const WindowSize& window)
    {
        // The menu's top line: the first label.
        for (std::size_t i = 0; i < m_ui->getCanvas().getElementCount(); ++i)
        {
            if (const auto* label =
                    dynamic_cast<const UILabel*>(m_ui->getCanvas().getElementAt(i)))
            {
                return label->scale
                    * UIDesignMapping::forWindow(window.width, window.height).scale;
            }
        }
        return 0.0f;
    };
    for (const UIScalePreset scale : kScales)
    {
        show(GameScreen::MainMenu, scale);
        render({1920, 1080});
        const float at1080 = headerTextHeight({1920, 1080});
        ASSERT_GT(at1080, 0.0f);
        EXPECT_FLOAT_EQ(at1080, 0.22f * scaleFactorOf(scale)) << "text ignores the interface scale";
        for (const WindowSize& window : {WindowSize{1280, 720}, WindowSize{1366, 768}})
        {
            render(window);
            EXPECT_GE(headerTextHeight(window), at1080 * 0.999f)
                << window.width << "x" << window.height << " at " << scaleFactorOf(scale) << "x";
        }
    }
}

// "Apply" was drawn no larger at 2x than at 1x: its box did not grow, so the
// text was fitted back down.
TEST_F(MenuWindowFitGl, FooterButtonTextGrowsWithTheScale_1623)
{
    const auto applyTextScale = [this](UIScalePreset scale)
    {
        show(GameScreen::Settings, scale);
        render({1920, 1080});
        const UIButton* apply = findButton("ui.settings.apply");
        if (apply == nullptr)
        {
            return 0.0f;
        }
        const UITheme& theme = m_ui->getTheme();
        return s_text->scaleToFit(apply->label, 0.4f * theme.defaultTextScale,
                                  apply->size.x - 2.0f * theme.buttonPadX);
    };
    const float at1x = applyTextScale(UIScalePreset::X1_0);
    ASSERT_GT(at1x, 0.0f);
    EXPECT_NEAR(applyTextScale(UIScalePreset::X2_0), 2.0f * at1x, 0.05f * at1x);
}

// A list opened near the bottom of the screen used to run off it.
TEST_F(MenuWindowFitGl, AnOpenListStaysOnTheScreen_1624)
{
    for (const UIScalePreset scale : kScales)
    {
        UICanvas canvas;
        const UITheme theme = UITheme::defaultTheme().withScale(scaleFactorOf(scale));
        auto owned = std::make_unique<UIDropdown>();
        UIDropdown* dropdown = owned.get();
        dropdown->position = {500.0f, 850.0f};
        dropdown->size = {600.0f, theme.dropdownHeight};
        dropdown->theme = &theme;
        dropdown->textRenderer = s_text.get();
        for (int i = 0; i < 5; ++i)
        {
            dropdown->options.push_back({std::to_string(i), "Option " + std::to_string(i)});
        }
        dropdown->open = true;
        canvas.addElement(std::move(owned));
        SpriteBatchRenderer& batch = m_ui->getSpriteBatchRenderer();
        {
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
            renderUICanvasLayers({&canvas}, batch, s_text.get(), 1920, 1080);
        }
        int lastRow = -1;
        for (float y = 0.0f; y < 1080.0f; y += 4.0f)
        {
            lastRow = std::max(lastRow, dropdown->optionAt({40.0f, y - 850.0f}));
        }
        EXPECT_EQ(lastRow, 4) << "at " << scaleFactorOf(scale) << "x the last rows are off screen";
    }
}

// 3D_E-1804: a mouse is never needed. Each stop of the Tab key can be used, and
// shows that it has the focus, at both ends of the interface scale.
TEST_F(MenuWindowFitGl, EveryTabStopWorksAndShowsTheFocus_1804)
{
    const WindowSize window{1280, 720};
    std::vector<std::pair<GameScreen, const char*>> places = {{GameScreen::MainMenu, nullptr},
                                                              {GameScreen::Paused, nullptr}};
    for (const char* page : kSettingsPages)
    {
        places.emplace_back(GameScreen::Settings, page);
    }
    for (const auto& [screen, page] : places)
    {
        for (const UIScalePreset scale : {UIScalePreset::X1_0, UIScalePreset::X2_0})
        {
            show(screen, scale);
            if (page != nullptr)
            {
                openSettingsPage(page);
                ASSERT_FALSE(HasFatalFailure());
            }
            m_ui->setFocusedElement(nullptr);
            render(window);
            m_ui->handleKey(GLFW_KEY_TAB, 0);
            UIElement* const first = m_ui->getFocusedElement();
            ASSERT_NE(first, nullptr);
            int stop = 0;
            do
            {
                SCOPED_TRACE(testing::Message() << gameScreenLabel(screen) << " "
                                                << (page != nullptr ? page : "") << " at "
                                                << scaleFactorOf(scale) << "x, stop " << stop);
                UIElement* const focused = m_ui->getFocusedElement();
                EXPECT_TRUE(focused->isEnabled());
                const std::vector<unsigned char> with = render(window);
                focused->focused = false;  // the look alone; the scroll stays
                const std::vector<unsigned char> without = render(window);
                focused->focused = true;
                int changed = 0;
                for (std::size_t i = 0; i < with.size(); i += 4)
                {
                    const int difference = std::abs(int{with[i]} - int{without[i]})
                                         + std::abs(int{with[i + 1]} - int{without[i + 1]})
                                         + std::abs(int{with[i + 2]} - int{without[i + 2]});
                    changed += difference > 60 ? 1 : 0;
                }
                EXPECT_GT(changed, 80) << "nothing shows where the focus is";
                m_ui->handleKey(GLFW_KEY_TAB, 0);
            } while (m_ui->getFocusedElement() != first && ++stop < 100);
            EXPECT_LT(stop, 100);
        }
    }
}

// And each kind of control on those pages does its work by keyboard.
TEST_F(MenuWindowFitGl, EveryKindOfControlWorksByKeyboard_1804)
{
    show(GameScreen::Settings, UIScalePreset::X1_0);
    int checkboxes = 0;
    int sliders = 0;
    int dropdowns = 0;
    for (const char* page : kSettingsPages)
    {
        SCOPED_TRACE(page);
        openSettingsPage(page);  // the buttons' turn: Enter on one opens its page
        ASSERT_FALSE(HasFatalFailure());
        render({1280, 720});
        m_ui->setFocusedElement(nullptr);
        m_ui->handleKey(GLFW_KEY_TAB, 0);
        UIElement* const first = m_ui->getFocusedElement();
        ASSERT_NE(first, nullptr);
        int stop = 0;
        do
        {
            UIElement* const focused = m_ui->getFocusedElement();
            if (auto* checkbox = dynamic_cast<UICheckbox*>(focused))
            {
                const bool before = checkbox->checked;
                m_ui->handleKey(GLFW_KEY_SPACE, 0);
                EXPECT_NE(checkbox->checked, before);
                ++checkboxes;
            }
            else if (auto* slider = dynamic_cast<UISlider*>(focused))
            {
                const float before = slider->value;
                m_ui->handleKey(before > slider->minValue ? GLFW_KEY_LEFT : GLFW_KEY_RIGHT, 0);
                EXPECT_NE(slider->value, before);
                ++sliders;
            }
            else if (auto* dropdown = dynamic_cast<UIDropdown*>(focused))
            {
                const int before = dropdown->selectedIndex;
                m_ui->handleKey(GLFW_KEY_ENTER, 0);
                m_ui->handleKey(before > 0 ? GLFW_KEY_UP : GLFW_KEY_DOWN, 0);
                m_ui->handleKey(GLFW_KEY_ENTER, 0);
                EXPECT_EQ(dropdown->selectedIndex, before > 0 ? before - 1 : before + 1);
                ++dropdowns;
            }
            m_ui->handleKey(GLFW_KEY_TAB, 0);
        } while (m_ui->getFocusedElement() != first && ++stop < 100);
        EXPECT_LT(stop, 100);
    }
    EXPECT_GT(checkboxes, 0);
    EXPECT_GT(sliders, 0);
    EXPECT_GT(dropdowns, 0);
}

// 3D_E-1804: "PAUSED" and the line under it stood on the dimmed game alone, near
// unreadable over a bright one.
TEST_F(MenuWindowFitGl, PauseCaptionsAreReadableOverAnyPicture_1804)
{
    for (const UITheme& look : {UITheme::defaultTheme(), UITheme::plumbline(),
                                UITheme::defaultTheme().withHighContrast()})
    {
        for (const float scale : {1.0f, 2.0f, 3.4f})
        {
            UICanvas canvas;
            buildPauseMenu(canvas, look.withScale(scale), s_text.get(), *m_ui);
            int captions = 0;
            for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
            {
                const auto* label = dynamic_cast<const UILabel*>(canvas.getElementAt(i));
                if (label == nullptr
                    || (label->text != tr("ui.pause.title") && label->text != tr("ui.pause.subtitle")))
                {
                    continue;
                }
                ++captions;
                const glm::vec2 size(s_text->measureTextWidth(label->text) * label->scale,
                                     s_text->getFont().getLineHeight() * label->scale);
                for (const glm::vec2& part : {glm::vec2(0.0f), glm::vec2(1.0f, 0.8f)})
                {
                    const glm::vec2 at = label->position + part * size;
                    for (const float picture : {0.0f, 1.0f})
                    {
                        glm::vec3 behind(picture);
                        for (std::size_t j = 0; j < i; ++j)
                        {
                            const auto* panel = dynamic_cast<const UIPanel*>(canvas.getElementAt(j));
                            if (panel != nullptr && at.x >= panel->position.x && at.y >= panel->position.y
                                && at.x < panel->position.x + panel->size.x
                                && at.y < panel->position.y + panel->size.y)
                            {
                                behind = ui_contrast::compositeOver(panel->backgroundColor, behind);
                            }
                        }
                        EXPECT_GE(ui_contrast::contrastRatio(label->color, behind), 4.5f)
                            << label->text << " at " << scale << "x over a picture of " << picture;
                    }
                }
            }
            EXPECT_EQ(captions, 2);
        }
    }
}

// 3D_E-1804: white words on a bright wall could not be seen at all.
TEST_F(MenuWindowFitGl, TextOnTheGamePictureIsReadableOverWhite_1804)
{
    Camera camera(glm::vec3(0.0f, 0.0f, 2.0f));
    const auto expectReadable = [this](std::unique_ptr<UIElement> element, const char* what)
    {
        m_ui->setRootScreen(GameScreen::None);
        m_ui->getCanvas().clear();
        m_ui->getCanvas().addElement(std::move(element));
        const std::vector<unsigned char> pixels = render({1280, 720}, 1.0f);
        int plate = 0;
        int words = 0;  // white, with the dark plate just beside them
        for (std::size_t i = 0; i < pixels.size(); i += 4)
        {
            const glm::vec3 color = glm::vec3(pixels[i], pixels[i + 1], pixels[i + 2]) / 255.0f;
            const bool isPlate = ui_contrast::contrastRatio(glm::vec3(1.0f), color) >= 4.5f;
            plate += isPlate ? 1 : 0;
            const std::size_t reach = 4 * 12;  // twelve pixels to either side
            if (color.r > 0.9f && i >= reach && i + reach < pixels.size())
            {
                words += pixels[i - reach] < 60 && pixels[i + reach] < 60 ? 1 : 0;
            }
        }
        EXPECT_GT(plate, 300) << what << " is white on white";
        EXPECT_GT(words, 10) << what << " has a plate and no words";
        m_ui->getCanvas().clear();
    };

    auto counter = std::make_unique<UIFpsCounter>();
    counter->position = {100.0f, 100.0f};
    counter->textRenderer = s_text.get();
    expectReadable(std::move(counter), "the frame rate");

    auto label = std::make_unique<UIWorldLabel>();
    label->text = "Gate";
    label->camera = &camera;
    label->textRenderer = s_text.get();
    expectReadable(std::move(label), "a label in the world");

    auto prompt = std::make_unique<UIInteractionPrompt>();
    prompt->camera = &camera;
    prompt->textRenderer = s_text.get();
    expectReadable(std::move(prompt), "a prompt");
}

TEST(MenuWindowFit, ThePlateMakesEveryTextColourReadableOverAnyPicture_1804)
{
    const std::pair<const char*, UITheme> looks[] = {
        {"default", UITheme::defaultTheme()},
        {"plumbline", UITheme::plumbline()},
        {"high contrast", UITheme::defaultTheme().withHighContrast()}};
    for (const auto& [name, look] : looks)
    {
        const std::pair<const char*, glm::vec3> colours[] = {
            {"textPrimary", look.textPrimary},   {"textSecondary", look.textSecondary},
            {"textDisabled", look.textDisabled}, {"textWarning", look.textWarning},
            {"textError", look.textError},       {"accent", glm::vec3(look.accent)}};
        for (const auto& [colourName, colour] : colours)
        {
            for (const float picture : {0.0f, 1.0f})
            {
                const glm::vec3 plate = ui_contrast::compositeOver(
                    glm::vec4(0.0f, 0.0f, 0.0f, TEXT_PLATE_OPACITY), glm::vec3(picture));
                EXPECT_GE(ui_contrast::contrastRatio(colour, plate), 4.5f)
                    << name << " " << colourName << " over a picture of " << picture;
            }
        }
    }
}

// 3D_E-1803: captions were drawn over the menus and hid their buttons.
TEST_F(MenuWindowFitGl, CaptionsWaitWhileAMenuIsOpen_1803)
{
    Engine engine;
    ASSERT_TRUE(m_ui->initialize(engine));
    ASSERT_TRUE(m_ui->getSpriteBatchRenderer().initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
    const WindowSize window{1280, 720};
    Subtitle caption;
    caption.text = "The gate of the court";
    caption.durationSeconds = 60.0f;

    for (const GameScreen screen : {GameScreen::Playing, GameScreen::MainMenu, GameScreen::Paused,
                                    GameScreen::Settings, GameScreen::Playing})
    {
        SCOPED_TRACE(gameScreenLabel(screen));
        show(screen, UIScalePreset::X1_0);
        engine.getSubtitleQueue().clear();
        const std::vector<unsigned char> without = render(window);
        engine.getSubtitleQueue().enqueue(caption);
        const std::vector<unsigned char> with = render(window);
        if (screen == GameScreen::Playing)
        {
            EXPECT_NE(with, without) << "no caption in play";
        }
        else
        {
            EXPECT_EQ(with, without) << "a caption covers the menu";
        }
        EXPECT_EQ(engine.getSubtitleQueue().size(), 1u) << "the caption must be there afterwards";
    }
    m_ui->shutdown();
}

// Drawing tells the queue which captions are off the screen, so they wait.
TEST_F(MenuWindowFitGl, ACaptionWithNoRoomKeepsItsTime_1441)
{
    Engine engine;
    ASSERT_TRUE(m_ui->initialize(engine));
    ASSERT_TRUE(m_ui->getSpriteBatchRenderer().initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
    show(GameScreen::Playing, UIScalePreset::X1_0);
    SubtitleQueue& queue = engine.getSubtitleQueue();
    queue.setSizePreset(SubtitleSizePreset::XL);
    Subtitle caption;
    caption.text = "And Moses went up into the mount, and a cloud covered the mountain for six days";
    caption.durationSeconds = 3.0f;
    for (int i = 0; i < 3; ++i)
    {
        queue.enqueue(caption);
    }

    render({800, 600});
    queue.tick(1.0f);
    ASSERT_EQ(queue.size(), 3u);
    EXPECT_FLOAT_EQ(queue.activeSubtitles().front().remainingSeconds, 3.0f);
    EXPECT_FLOAT_EQ(queue.activeSubtitles().back().remainingSeconds, 2.0f);
    m_ui->shutdown();
}

// Drawn with the interface font: the tails of the letters stay on the plate.
TEST_F(MenuWindowFitGl, NothingOfACaptionHangsBelowItsPlate_1615)
{
    Engine engine;
    ASSERT_TRUE(m_ui->initialize(engine));
    ASSERT_TRUE(m_ui->getSpriteBatchRenderer().initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
    m_ui->setHighContrastMode(true);  // an opaque black plate
    show(GameScreen::None, UIScalePreset::X1_0);
    Subtitle caption;
    caption.text = "gypqj";
    caption.category = SubtitleCategory::Narrator;
    caption.durationSeconds = 60.0f;
    engine.getSubtitleQueue().enqueue(caption);

    const WindowSize window{1280, 720};
    for (const SubtitleSizePreset preset : {SubtitleSizePreset::Small, SubtitleSizePreset::XL})
    {
        SCOPED_TRACE(subtitleScaleFactorOf(preset));
        engine.getSubtitleQueue().setSizePreset(preset);
        const std::vector<unsigned char> pixels = render(window, 0.5f);
        const auto red = [&](int x, int rowFromBottom)
        {
            return static_cast<int>(pixels[static_cast<std::size_t>(rowFromBottom * window.width
                                                                    + x) * 4]);
        };
        // The plate's bottom left corner: the first black pixel from below.
        const auto lowestBlack = [&]
        {
            for (int y = 0; y < window.height; ++y)
            {
                for (int x = 0; x < window.width; ++x)
                {
                    if (red(x, y) == 0)
                    {
                        return y;
                    }
                }
            }
            return -1;
        };
        const int plateBottom = lowestBlack();
        ASSERT_GT(plateBottom, 0) << "no caption plate";
        int below = 0;
        for (int y = 0; y < plateBottom; ++y)
        {
            for (int x = 0; x < window.width; ++x)
            {
                below += std::abs(red(x, y) - 128) > 2 ? 1 : 0;
            }
        }
        EXPECT_EQ(below, 0) << "pixels of the text under the plate";
    }
    m_ui->shutdown();
}

// The frame loop's own two steps: what the clock gives while a menu is open must
// not use up the caption's time. The main menu is the end of that game.
TEST_F(MenuWindowFitGl, ACaptionKeepsItsTimeBehindAMenuAndEndsWithTheGame_1803)
{
    Engine engine;
    ASSERT_TRUE(m_ui->initialize(engine));
    WorldClock clock;
    SubtitleQueue& queue = engine.getSubtitleQueue();
    const auto pass = [&](float seconds)
    { queue.tick(clock.tick(seconds, m_ui->getCurrentScreen(), engine.getPhysicsWorld())); };
    Subtitle caption;
    caption.text = "The gate of the court";
    caption.durationSeconds = 3.0f;

    m_ui->setRootScreen(GameScreen::Playing);
    queue.enqueue(caption);
    pass(1.0f);
    m_ui->applyIntent(GameScreenIntent::Pause);
    ASSERT_EQ(m_ui->getCurrentScreen(), GameScreen::Paused);
    pass(60.0f);
    m_ui->applyIntent(GameScreenIntent::OpenSettings);
    pass(60.0f);
    ASSERT_EQ(queue.size(), 1u) << "it ran out behind the menu";
    EXPECT_NEAR(queue.activeSubtitles().front().remainingSeconds, 2.0f, 1e-4f);

    m_ui->applyIntent(GameScreenIntent::CloseSettings);
    EXPECT_EQ(queue.size(), 1u);
    m_ui->applyIntent(GameScreenIntent::QuitToMain);
    ASSERT_EQ(m_ui->getCurrentScreen(), GameScreen::MainMenu);
    EXPECT_TRUE(queue.empty()) << "it would go on in the next game";
    m_ui->shutdown();
}
