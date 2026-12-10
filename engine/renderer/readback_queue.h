// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file readback_queue.h
/// @brief Order bookkeeping for a ring of GPU-to-CPU readback slots, without GL.
#pragma once

#include <functional>

namespace Vestige
{

/// @brief Tracks which slots of a readback ring hold a copy still in flight.
///
/// A slot is written, then read only once the caller reports its copy has
/// finished. The queue never offers a slot the caller has not reported
/// finished, for writing or for reading; a caller that answers from a
/// non-blocking fence poll therefore never waits on the GPU (3D_E-1218).
class ReadbackQueue
{
public:
    /// @param slotCount Number of slots in the ring; values below 1 become 1.
    explicit ReadbackQueue(int slotCount);

    int slotCount() const { return m_slotCount; }

    /// @brief Slots written and not yet taken.
    int pendingCount() const { return m_pending; }

    /// @brief Slot to write next, or -1 while every slot is still in flight.
    int writeSlot() const;

    /// @brief Records that writeSlot() was written. Ignored while it is -1.
    void markWritten();

    /// @brief Frees finished slots, oldest first, stopping at the first one
    ///        still in flight.
    /// @param isFinished Asked about pending slots, oldest first, until one
    ///        answers false.
    /// @return The newest slot freed, or -1 when none had finished. Read it
    ///         before the next markWritten(): the slot is free to reuse.
    int takeFinished(const std::function<bool(int slot)>& isFinished);

    /// @brief Forgets every pending slot.
    void clear();

private:
    int m_slotCount;
    int m_oldest = 0;
    int m_pending = 0;
};

} // namespace Vestige
