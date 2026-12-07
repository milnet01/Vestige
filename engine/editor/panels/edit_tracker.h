// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file edit_tracker.h
/// @brief Undo bracketing for blocks of ImGui widgets in the inspector.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <optional>

namespace Vestige
{

class GroupEditWatch;

/// @brief Phase 10.9 Slice 12 Ed1 — per-widget activation tracker.
///
/// Pre-Ed1 the inspector blocks used
///     `if (changed && ImGui::IsItemDeactivatedAfterEdit())`
/// at the *end* of a multi-widget block. `IsItemDeactivatedAfterEdit()`
/// only queries the most recently submitted item, so drag-release
/// events on every widget except the last were silently dropped from
/// the undo history — releasing a drag on "Rate" recorded nothing,
/// only the final widget's release fired the push.
///
/// This tracker is called immediately after each widget so per-widget
/// activation/deactivation states are aggregated correctly across the
/// whole block. `shouldCommit()` then triggers undo on either:
///   - drag end (anyDeactivated → push at end-of-drag, one entry per drag), or
///   - a change while no tracked widget is active (a combo pick, or a value
///     set by code). A change while a widget is held is part of a gesture
///     and is recorded when it ends; before 3D_E-0722 every frame of a drag
///     pushed its own entry, so one drag took one undo per frame.
///
/// Ed2 extends the same tracker to the water / cloth / rigid-body /
/// emissive-light / material inspectors.
struct EditTracker
{
    bool anyActivated   = false;
    bool anyActive      = false;  ///< A widget is held (mid-drag / pressed).
    bool anyDeactivated = false;
    bool anyEnded       = false;  ///< A widget deactivated, edited or not.
    bool changed        = false;

    /// Track the just-submitted ImGui item.
    void track(bool widgetChanged)
    {
        changed |= widgetChanged;
        if (ImGui::IsItemActivated())             anyActivated   = true;
        if (ImGui::IsItemActive())                anyActive      = true;
        if (ImGui::IsItemDeactivatedAfterEdit())  anyDeactivated = true;
        if (ImGui::IsItemDeactivated())           anyEnded       = true;
    }

    /// Track a widget drawn inside @p watch whose own items cannot be tracked
    /// (the curve and gradient editors). Call right after watch.end(), with
    /// what it returned. Before 3D_E-1110 a curve drag only reported
    /// `changed`, so every frame of the drag recorded its own step.
    void trackGroup(GroupEditWatch& watch, bool released, bool widgetChanged);

    /// True when the block should record a single undo entry this frame.
    bool shouldCommit() const
    {
        return anyDeactivated || (changed && !anyActivated && !anyActive);
    }
};

/// @brief Remembers a block's value from the frame a drag started.
///
/// A drag edits the value live every frame and is recorded once, when it
/// ends. By then the snapshot a block takes at the top of the frame already
/// holds the dragged value, so the undo "before" has to be the snapshot from
/// the frame the drag started (3D_E-0722). Only one ImGui
/// item is active at a time, so one instance per inspector section is enough;
/// @a ownerId resets it if the selection changes mid-drag.
template <typename T>
class DragUndo
{
public:
    /// @brief Call once per block per frame, after its widgets.
    /// @param tracker    The block's tracker for this frame.
    /// @param frameStart The block's value before its widgets ran this frame.
    /// @param ownerId    The entity being edited.
    /// @return The value to record as the undo "before" when the block should
    ///         push an entry this frame; empty otherwise.
    std::optional<T> commitBefore(const EditTracker& tracker, const T& frameStart,
                                  std::uint32_t ownerId)
    {
        if (ownerId != m_ownerId)
        {
            m_origin.reset();
            m_ownerId = ownerId;
        }
        if (tracker.anyActivated && !m_origin)
        {
            m_origin = frameStart;
        }
        if (tracker.shouldCommit())
        {
            T before = m_origin.value_or(frameStart);
            m_origin.reset();
            return before;
        }
        if (tracker.anyEnded)
        {
            m_origin.reset();  // a click that edited nothing
        }
        return std::nullopt;
    }

private:
    std::optional<T> m_origin;
    std::uint32_t m_ownerId = 0;
};

/// @brief Watches a block of widgets drawn between begin() and end(), for a
///        block whose widgets cannot each be tracked (the material inspector).
///
/// Before 3D_E-0766 that block asked ImGui::IsAnyItemActive(), which is true
/// for ANY held widget in the whole UI: releasing a transform field or typing
/// in the Save dialog pushed a "Change Material property" step. ImGui's group
/// reports itself active only while a widget inside it is held.
class GroupEditWatch
{
public:
    void begin() { ImGui::BeginGroup(); }

    /// @return True on the frame a held widget inside the group is released.
    bool end()
    {
        ImGui::EndGroup();
        const bool activeNow = ImGui::IsItemActive();
        const bool released = m_active && !activeNow;
        m_activated = activeNow && !m_active;
        m_active = activeNow;
        return released;
    }

    /// True while a widget inside the group is held.
    bool active() const { return m_active; }

    /// True on the frame a widget inside the group became held.
    bool activated() const { return m_activated; }

    /// @brief Remembers whether the current hold edited anything.
    /// @return True on the release that ends a hold which edited something.
    bool editedOnRelease(bool released, bool changedThisFrame)
    {
        m_edited = m_edited || changedThisFrame;
        const bool edited = released && m_edited;
        if (!m_active)
        {
            m_edited = false;
        }
        return edited;
    }

private:
    bool m_active = false;
    bool m_activated = false;
    bool m_edited = false;
};

inline void EditTracker::trackGroup(GroupEditWatch& watch, bool released, bool widgetChanged)
{
    changed |= widgetChanged;
    if (watch.activated())                              anyActivated   = true;
    if (watch.active())                                 anyActive      = true;
    if (watch.editedOnRelease(released, widgetChanged)) anyDeactivated = true;
    if (released)                                       anyEnded       = true;
}

/// @brief A GroupEditWatch that also remembers the block's value from before
///        the edit, for a block that records one undo step per edit.
///
/// The light inspectors (3D_E-0783) draw their fields through helpers that
/// submit several widgets each, so no widget can be tracked on its own.
template <typename T>
class GroupUndo
{
public:
    /// @brief Call before the block's widgets.
    /// @param current The block's value before its widgets run this frame.
    /// @param ownerId The entity being edited; a new one starts afresh.
    void begin(const T& current, std::uint32_t ownerId)
    {
        if (!m_watch.active() || ownerId != m_ownerId)
        {
            m_before  = current;
            m_ownerId = ownerId;
        }
        m_watch.begin();
    }

    /// @brief Call after the block's widgets.
    /// @return The value from before the edit, on the frame a held widget
    ///         inside the block is released; empty otherwise.
    std::optional<T> end()
    {
        if (m_watch.end())
        {
            return m_before;
        }
        return std::nullopt;
    }

private:
    GroupEditWatch m_watch;
    T m_before{};
    std::uint32_t m_ownerId = 0;
};

}  // namespace Vestige
