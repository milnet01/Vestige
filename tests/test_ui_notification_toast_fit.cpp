// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ui_notification_toast_fit.cpp
/// @brief Toasts with more text than one line holds, measured with the real
///        interface font: the text keeps its size, stays inside its box, and a
///        box that grew does not cover the next toast.

#include "gl_test_fixture.h"

#include "renderer/text_renderer.h"
#include "systems/ui_system.h"
#include "ui/ui_label.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_panel.h"
#include "ui/ui_theme.h"
#include "utils/rtl.h"

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

/// Every line of @a toast at @a typePx, joined with spaces.
std::string textAt(const UINotificationToast& toast, float typePx, float fontPx)
{
    std::string joined;
    for (std::size_t i = 0; i < toast.getChildCount(); ++i)
    {
        const auto* label = dynamic_cast<const UILabel*>(toast.getChildAt(i));
        if (label != nullptr && std::abs(label->scale * fontPx - typePx) < 0.01f)
        {
            joined += (joined.empty() ? "" : " ") + label->text;
        }
    }
    return joined;
}

class UINotificationToastFitTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ASSERT_TRUE(m_text.initialize(std::string(VESTIGE_FONT_DIR) + "/inter_tight.ttf",
                                      std::string(VESTIGE_FONT_DIR) + "/..", 48));
        m_fontPx = static_cast<float>(m_text.getFont().getPixelSize());
    }

    /// Shows @a shown on a fresh HUD at @a preset and returns its toasts.
    std::vector<UINotificationToast*> show(UISystem& ui, UIScalePreset preset,
                                           const std::vector<Notification>& shown)
    {
        ui.setTextRenderer(&m_text);
        ui.setScalePreset(preset);
        ui.setRootScreen(GameScreen::Playing);
        for (const Notification& n : shown)
        {
            ui.getNotifications().push(n);
        }
        ui.update(0.5f);
        return toastsOf(ui);
    }

    static std::vector<UINotificationToast*> toastsOf(UISystem& ui)
    {
        std::vector<UINotificationToast*> toasts;
        auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
        for (std::size_t i = 0; stack != nullptr && i < stack->getChildCount(); ++i)
        {
            if (auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(i)))
            {
                toasts.push_back(toast);
            }
        }
        return toasts;
    }

    /// Each line, as the font measures it, is inside the box and clear of the
    /// line below it.
    void expectLinesInsideTheBox(const UINotificationToast& toast) const
    {
        const float lineHeight = m_text.getFontStack().fontAt(0)->getAscender()
                               - m_text.getFontStack().fontAt(0)->getDescender();
        for (std::size_t i = 0; i < toast.getChildCount(); ++i)
        {
            const auto* label = dynamic_cast<const UILabel*>(toast.getChildAt(i));
            ASSERT_NE(label, nullptr);
            SCOPED_TRACE(label->text);
            EXPECT_LE(label->position.x + m_text.measureTextWidth(label->text) * label->scale,
                      toast.size.x);
            const float floor = (i + 1 < toast.getChildCount())
                ? toast.getChildAt(i + 1)->position.y
                : toast.size.y;
            EXPECT_LE(label->position.y + lineHeight * label->scale, floor);
        }
    }

    TextRenderer m_text;
    float m_fontPx = 0.0f;
};

Notification longNotification()
{
    Notification n;
    n.title = "The offering for the sanctuary is recorded";
    n.body  = "Your progress has been saved to the first slot, and the previous save was "
              "kept beside it in case you want to go back.";
    n.durationSeconds = 4.0f;
    return n;
}

} // namespace

TEST_F(UINotificationToastFitTest, LongTextWrapsAtFullSizeInsideAGrowingBox)
{
    for (const UIScalePreset preset : {UIScalePreset::X1_0, UIScalePreset::X2_0})
    {
        SCOPED_TRACE(scaleFactorOf(preset));
        UISystem ui;
        const auto toasts = show(ui, preset, {longNotification()});
        ASSERT_FALSE(toasts.empty());
        const UINotificationToast& toast = *toasts[0];

        // Found by its size, so text drawn any smaller is missing here.
        EXPECT_EQ(textAt(toast, ui.getTheme().typeBody, m_fontPx), longNotification().title);
        EXPECT_EQ(textAt(toast, ui.getTheme().typeCaption, m_fontPx), longNotification().body);
        EXPECT_GT(toast.getChildCount(), 2u);
        EXPECT_GT(toast.growth(), 0.0f);
        expectLinesInsideTheBox(toast);
    }
}

// Some of these lines start with a Latin word; each still reads the Hebrew way.
TEST_F(UINotificationToastFitTest, EveryLineOfAHebrewToastReadsRightToLeft)
{
    Notification n;
    n.title = "שלום";
    n.body  = "שלום FXAA SMAA MSAA FXAA SMAA MSAA FXAA SMAA MSAA FXAA SMAA MSAA FXAA SMAA";
    n.durationSeconds = 4.0f;
    UISystem ui;
    const auto toasts = show(ui, UIScalePreset::X1_0, {n});
    ASSERT_FALSE(toasts.empty());
    ASSERT_GT(toasts[0]->getChildCount(), 2u) << "the body did not wrap";
    for (std::size_t i = 0; i < toasts[0]->getChildCount(); ++i)
    {
        const auto* label = dynamic_cast<const UILabel*>(toasts[0]->getChildAt(i));
        ASSERT_NE(label, nullptr);
        EXPECT_TRUE(rtl::isRightToLeft(label->text)) << label->text;
        EXPECT_NEAR(label->position.x + m_text.measureTextWidth(label->text) * label->scale,
                    toasts[0]->size.x - ui.getTheme().buttonPadX * 0.5f, 0.01f)
            << "not at the right edge: " << label->text;
    }
    expectLinesInsideTheBox(*toasts[0]);
}

TEST_F(UINotificationToastFitTest, TextPastTheMostLinesEndsInAnEllipsis)
{
    Notification n = longNotification();
    n.body += " " + n.body + " " + n.body;
    UISystem ui;
    const auto toasts = show(ui, UIScalePreset::X1_0, {n});
    ASSERT_FALSE(toasts.empty());
    ASSERT_LE(toasts[0]->getChildCount(),
              UINotificationToast::MAX_TITLE_LINES + UINotificationToast::MAX_BODY_LINES);
    const std::string body = textAt(*toasts[0], ui.getTheme().typeCaption, m_fontPx);
    const std::string ellipsis = "…";
    ASSERT_GT(body.size(), ellipsis.size());
    EXPECT_EQ(body.substr(body.size() - ellipsis.size()), ellipsis);
    expectLinesInsideTheBox(*toasts[0]);
}

// Three long toasts at double size are taller than a 720-line window. The last
// waits, and shows for its whole time once there is room.
TEST_F(UINotificationToastFitTest, ToastsWithNoRoomWaitForIt_1442)
{
    UISystem ui;
    ui.renderUI(1280, 720);  // tells it the window's size; there is nothing to draw
    std::vector<Notification> three(3, longNotification());
    for (std::size_t i = 0; i < three.size(); ++i)
    {
        three[i].title = std::to_string(i) + " " + three[i].title;
    }
    show(ui, UIScalePreset::X2_0, three);

    const auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
    ASSERT_NE(stack, nullptr);
    std::map<std::string, float> secondsShown;
    constexpr float kFrame = 0.1f;
    for (int frame = 0; frame < 200 && !ui.getNotifications().empty(); ++frame)
    {
        std::size_t visible = 0;
        for (const UINotificationToast* toast : toastsOf(ui))
        {
            if (toast->alpha > 0.0f)
            {
                ++visible;
                EXPECT_LE(stack->position.y + toast->position.y + toast->size.y, 720.0f);
                secondsShown[toast->accessible().label] += kFrame;
            }
        }
        if (frame == 0)
        {
            EXPECT_GT(visible, 0u);
            EXPECT_LT(visible, 3u) << "this window has room for all three";
        }
        ui.update(kFrame);
    }
    EXPECT_TRUE(ui.getNotifications().empty());
    for (const Notification& n : three)
    {
        // Less than its 4 s: show() uses up half a second of the first frame.
        EXPECT_GT(secondsShown[n.title], 3.0f) << n.title;
    }
}

TEST_F(UINotificationToastFitTest, AGrownToastPushesTheNextOnesDown)
{
    Notification first = longNotification();
    first.durationSeconds = 1.0f;
    Notification second;
    second.title = "Item collected";
    second.durationSeconds = 4.0f;

    UISystem ui;
    const auto toasts = show(ui, UIScalePreset::X1_0, {first, second});
    ASSERT_GE(toasts.size(), 2u);
    const float top = toasts[0]->position.y;
    EXPECT_GT(toasts[1]->position.y, toasts[0]->position.y + toasts[0]->size.y);

    // The long one ends. The short one takes its slot, at its own height.
    ui.update(1.0f);
    ASSERT_EQ(ui.getNotifications().size(), 1u);
    EXPECT_FLOAT_EQ(toasts[0]->position.y, top);
    EXPECT_FLOAT_EQ(toasts[0]->growth(), 0.0f);

    // The slot below goes back to where a HUD with short toasts has it.
    ui.getNotifications().push(second);
    ui.update(0.1f);
    UISystem fresh;
    const auto shortToasts = show(fresh, UIScalePreset::X1_0, {second, second});
    ASSERT_GE(shortToasts.size(), 2u);
    EXPECT_FLOAT_EQ(toasts[1]->position.y, shortToasts[1]->position.y);
}
