// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ui_focus_ring_render.cpp
/// @brief Every control that takes keyboard focus draws the same focus ring,
///        and an open dropdown list marks its chosen row by shape as well as
///        by colour.

#include "gl_test_fixture.h"
#include "lsan_guard.h"

#include "renderer/text_renderer.h"
#include "systems/ui_system.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_button.h"
#include "ui/ui_canvas.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_keybind_row.h"
#include "ui/ui_overlay_gl_state.h"
#include "ui/ui_slider.h"
#include "ui/ui_theme.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using Vestige::Test::GLTestFixture;

namespace
{

constexpr int W = 640;
constexpr int H = 240;
constexpr glm::vec2 kControlPos{40.0f, 40.0f};

/// A theme whose accent is the only red thing, so red marks the ring and the
/// chosen row's bar.
Vestige::UITheme redAccentTheme(float scale)
{
    const glm::vec4 blue(0.0f, 0.0f, 1.0f, 1.0f);
    Vestige::UITheme theme;
    theme.accent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
    theme.bgRaised = blue;
    theme.panelStroke = blue;
    theme.panelStrokeStrong = blue;
    theme.progressBarEmpty = blue;
    theme.rule = blue;
    return theme.withScale(scale);
}

/// True when the centre of pixel (@a x, @a y) lies in the rectangle.
bool contains(const glm::vec2& pos, const glm::vec2& size, int x, int y)
{
    const glm::vec2 p(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
    return p.x > pos.x && p.x < pos.x + size.x && p.y > pos.y && p.y < pos.y + size.y;
}

class UIFocusRingRenderTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ASSERT_TRUE(m_batch.initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
    }

    /// Runs @a draw with the overlay's state bound to a black W x H image, and
    /// returns which pixels came out red, row by row from the top.
    std::vector<bool> redPixels(const std::function<void()>& draw)
    {
        GLuint tex = 0;
        GLuint fbo = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        {
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
            const Vestige::UIOverlayGlState overlay(W, H);
            draw();
        }

        std::vector<unsigned char> px(static_cast<std::size_t>(W) * H * 4u);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);

        std::vector<bool> red(static_cast<std::size_t>(W) * H);
        for (int y = 0; y < H; ++y)
        {
            for (int x = 0; x < W; ++x)
            {
                // glReadPixels rows run bottom to top.
                const std::size_t i = static_cast<std::size_t>((H - 1 - y) * W + x) * 4u;
                red[static_cast<std::size_t>(y * W + x)] =
                    px[i] > 127 && px[i + 1] < 100 && px[i + 2] < 100;
            }
        }
        return red;
    }

    std::vector<bool> redPixelsOf(Vestige::UICanvas& canvas)
    {
        return redPixels([&] { Vestige::renderUICanvasLayers({&canvas}, m_batch, nullptr, W, H); });
    }

    Vestige::SpriteBatchRenderer m_batch;
};

/// One control to focus, and the size of the part its ring goes round.
struct FocusCase
{
    const char* name;
    std::function<std::unique_ptr<Vestige::UIElement>(const Vestige::UITheme&)> make;
    std::function<glm::vec2(const Vestige::UIElement&, const Vestige::UITheme&)> ringed;
};

template <typename Widget>
std::unique_ptr<Vestige::UIElement> makeControl(const Vestige::UITheme& theme,
                                                const glm::vec2& size)
{
    auto w = std::make_unique<Widget>();
    w->position = kControlPos;
    w->size = size;
    w->theme = &theme;
    return w;
}

std::vector<FocusCase> focusCases()
{
    using namespace Vestige;
    const auto wholeControl = [](const UIElement& e, const UITheme&) { return e.size; };
    return {
        {"button", [](const UITheme& t) { return makeControl<UIButton>(t, {200, t.buttonHeight}); },
         wholeControl},
        {"checkbox", [](const UITheme& t) { return makeControl<UICheckbox>(t, {180, 20}); },
         [](const UIElement&, const UITheme& t) { return glm::vec2(t.checkboxSize); }},
        {"slider", [](const UITheme& t)
         {
             auto e = makeControl<UISlider>(t, {420, t.sliderHeight});
             auto& slider = static_cast<UISlider&>(*e);
             // Half way along: at the minimum the thumb pokes out past the box.
             slider.value = (slider.minValue + slider.maxValue) * 0.5f;
             return e;
         },
         wholeControl},
        {"dropdown", [](const UITheme& t) { return makeControl<UIDropdown>(t, {500, t.dropdownHeight}); },
         wholeControl},
        {"key-binding row", [](const UITheme& t) { return makeControl<UIKeybindRow>(t, {520, 96}); },
         wholeControl},
    };
}

} // namespace

TEST_F(UIFocusRingRenderTest, EveryFocusableControlDrawsTheSameRing)
{
    for (const float scale : {1.0f, 2.0f})
    {
        const Vestige::UITheme theme = redAccentTheme(scale);
        for (const FocusCase& c : focusCases())
        {
            SCOPED_TRACE(std::string(c.name) + " at " + std::to_string(scale) + "x");
            Vestige::UICanvas canvas;
            auto owned = c.make(theme);
            Vestige::UIElement& control = *owned;
            canvas.addElement(std::move(owned));

            const std::vector<bool> plain = redPixelsOf(canvas);
            control.focused = true;
            const std::vector<bool> focused = redPixelsOf(canvas);

            const glm::vec2 size = c.ringed(control, theme);
            const glm::vec2 offset(theme.focusRingOffset);
            const glm::vec2 thick(theme.focusRingThickness);
            const glm::vec2 outerPos = kControlPos - offset;
            const glm::vec2 outerSize = size + 2.0f * offset;

            int strayRed = 0;
            int missingRing = 0;
            int unfocusedRed = 0;
            for (int y = 0; y < H; ++y)
            {
                for (int x = 0; x < W; ++x)
                {
                    if (contains(kControlPos, size, x, y))
                    {
                        continue;  // the control's own accent parts live here
                    }
                    const std::size_t i = static_cast<std::size_t>(y * W + x);
                    const bool onRing = contains(outerPos, outerSize, x, y)
                        && !contains(outerPos + thick, outerSize - 2.0f * thick, x, y);
                    unfocusedRed += plain[i] ? 1 : 0;
                    strayRed += (focused[i] && !onRing) ? 1 : 0;
                    missingRing += (!focused[i] && onRing) ? 1 : 0;
                }
            }
            EXPECT_EQ(unfocusedRed, 0) << "accent colour outside a control without focus";
            EXPECT_EQ(missingRing, 0) << "parts of the focus ring are not drawn";
            EXPECT_EQ(strayRed, 0) << "accent colour outside the ring";
        }
    }
}

TEST_F(UIFocusRingRenderTest, OpenDropdownMarksTheChosenRowWithABar)
{
    const Vestige::UITheme theme = redAccentTheme(1.0f);
    // Never initialised, so it draws no words: only the list's shapes are left.
    Vestige::TextRenderer noWords;
    Vestige::UIDropdown dropdown;
    dropdown.position = kControlPos;
    dropdown.size = {300.0f, theme.dropdownHeight};
    dropdown.options = {{"a", "A"}, {"b", "B"}, {"c", "C"}};
    dropdown.theme = &theme;
    dropdown.textRenderer = &noWords;
    dropdown.open = true;

    for (int chosen = 0; chosen < 3; ++chosen)
    {
        SCOPED_TRACE(chosen);
        dropdown.selectedIndex = chosen;
        const std::vector<bool> red = redPixels([&]
        {
            // render() notes where the box is; the image is then cleared so
            // the open box's own accent border is not counted.
            m_batch.begin(W, H);
            dropdown.render(m_batch, {0.0f, 0.0f}, W, H);
            m_batch.end();
            glClear(GL_COLOR_BUFFER_BIT);
            m_batch.begin(W, H);
            dropdown.renderOpenList(m_batch, W, H);
            m_batch.end();
        });

        // optionAt names the row under a point given relative to the box.
        const int probeX = static_cast<int>(kControlPos.x) + 2;
        std::vector<int> redPerRow(3, 0);
        std::vector<int> heightPerRow(3, 0);
        for (int y = 0; y < H; ++y)
        {
            const int row = dropdown.optionAt(
                {2.5f, static_cast<float>(y) + 0.5f - kControlPos.y});
            if (row >= 0)
            {
                const std::size_t r = static_cast<std::size_t>(row);
                ++heightPerRow[r];
                redPerRow[r] += red[static_cast<std::size_t>(y * W + probeX)] ? 1 : 0;
            }
        }
        for (int row = 0; row < 3; ++row)
        {
            const std::size_t r = static_cast<std::size_t>(row);
            ASSERT_GT(heightPerRow[r], 0);
            EXPECT_EQ(redPerRow[r], row == chosen ? heightPerRow[r] : 0) << "row " << row;
        }
    }
}
