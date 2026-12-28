// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file subtitle.cpp
/// @brief `SubtitleQueue` implementation.

#include "ui/subtitle.h"
#include "ui/text_wrap.h"
#include "utils/utf8.h"

#include <algorithm>

namespace Vestige
{

std::vector<std::string> wrapSubtitleText(const std::string& text,
                                          std::size_t maxCharsPerLine,
                                          std::size_t maxLines)
{
    if (maxCharsPerLine == 0)
    {
        return {};
    }
    return wrapText(text,
                    [maxCharsPerLine](const std::string& line)
                    {
                        return utf8::letterCount(line) <= maxCharsPerLine;
                    },
                    maxLines);
}

float subtitleScaleFactorOf(SubtitleSizePreset preset)
{
    switch (preset)
    {
        case SubtitleSizePreset::Small:  return 1.00f;
        case SubtitleSizePreset::Medium: return 1.25f;
        case SubtitleSizePreset::Large:  return 1.50f;
        case SubtitleSizePreset::XL:     return 2.00f;
    }
    return 1.0f;
}

const std::vector<ActiveSubtitle>& SubtitleQueue::activeSubtitles() const
{
    // Phase 10.9 P5: disabling the queue hides every caption from the
    // consumer's view without clearing internal state, so captions
    // enqueued during a disabled window keep their countdown and
    // re-enabling shows only what would still be on screen.
    static const std::vector<ActiveSubtitle> kEmpty;
    return m_enabled ? m_active : kEmpty;
}

std::size_t SubtitleQueue::size() const
{
    return m_enabled ? m_active.size() : 0u;
}

bool SubtitleQueue::empty() const
{
    return !m_enabled || m_active.empty();
}

void SubtitleQueue::enqueue(const Subtitle& subtitle)
{
    // Push newest; if at capacity evict the oldest entry so the
    // currently-speaking line isn't dropped in favour of a stale one.
    if (m_maxConcurrent > 0
        && static_cast<int>(m_active.size()) >= m_maxConcurrent)
    {
        m_active.erase(m_active.begin());
    }

    ActiveSubtitle entry;
    entry.subtitle = subtitle;
    entry.remainingSeconds = std::max(0.0f, subtitle.durationSeconds);
    m_active.push_back(entry);
}

void SubtitleQueue::tick(float deltaTime)
{
    for (auto& entry : m_active)
    {
        if (entry.heldBack && m_enabled)
        {
            entry.waitedSeconds += deltaTime;
        }
        else
        {
            entry.remainingSeconds -= deltaTime;
        }
    }
    const auto isOver = [this](const ActiveSubtitle& e)
    {
        const bool notWorthShowing = e.heldBack && m_enabled
            && (e.remainingSeconds < MIN_RETURN_SECONDS || e.waitedSeconds >= MAX_WAIT_SECONDS);
        return e.remainingSeconds <= 0.0f || notWorthShowing;
    };
    m_active.erase(
        std::remove_if(m_active.begin(), m_active.end(), isOver),
        m_active.end());
}

void SubtitleQueue::showOnlyNewest(std::size_t count)
{
    for (std::size_t i = 0; i < m_active.size(); ++i)
    {
        m_active[i].heldBack = i + count < m_active.size();
    }
}

void SubtitleQueue::setMaxConcurrent(int n)
{
    m_maxConcurrent = n;
    if (n >= 0 && static_cast<int>(m_active.size()) > n)
    {
        // Drop oldest entries until we fit. erase(begin, begin+k) is
        // O(k) but the cap is small (3 by default).
        const std::size_t toDrop = m_active.size() - static_cast<std::size_t>(n);
        m_active.erase(m_active.begin(),
                       m_active.begin() + static_cast<std::ptrdiff_t>(toDrop));
    }
}

} // namespace Vestige
