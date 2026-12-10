// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file readback_queue.cpp
/// @brief ReadbackQueue implementation.
#include "renderer/readback_queue.h"

#include <algorithm>

namespace Vestige
{

ReadbackQueue::ReadbackQueue(int slotCount)
    : m_slotCount(std::max(slotCount, 1))
{
}

int ReadbackQueue::writeSlot() const
{
    if (m_pending >= m_slotCount)
    {
        return -1;
    }
    return (m_oldest + m_pending) % m_slotCount;
}

void ReadbackQueue::markWritten()
{
    if (m_pending < m_slotCount)
    {
        ++m_pending;
    }
}

int ReadbackQueue::takeFinished(const std::function<bool(int slot)>& isFinished)
{
    int newest = -1;
    while (m_pending > 0 && isFinished(m_oldest))
    {
        newest = m_oldest;
        m_oldest = (m_oldest + 1) % m_slotCount;
        --m_pending;
    }
    return newest;
}

void ReadbackQueue::clear()
{
    m_oldest = 0;
    m_pending = 0;
}

} // namespace Vestige
