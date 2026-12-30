// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_ref.h
/// @brief Who a deed and a memory speak of: an entity id, or one of two stand-ins.
#pragma once

#include <cstdint>

namespace Vestige
{

/// @brief Who did something, or to whom: an entity id, or one of these.
namespace MindRef
{
constexpr std::uint32_t NOBODY = 0;            ///< Or not known.
constexpr std::uint32_t PLAYER = 0xFFFFFFFEu;  ///< The player has no entity.
}

} // namespace Vestige
