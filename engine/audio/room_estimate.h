// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file room_estimate.h
/// @brief The size and absorption of the room an acoustic probe stands in.
#pragma once

#include "audio/acoustic_baker.h"

#include <glm/glm.hpp>

#include <vector>

namespace Vestige
{

/// @brief Measures the room round @p probePos by casting rays every way
///        against @p tris (any thread, no physics access).
///
/// Each ray stands for an equal share of all directions, so its distance gives
/// a share of the volume and, with the angle it meets the wall at, a share of
/// the wall. Exact for a room all of which the probe can see; what a pillar
/// hides is left out. A ray several times longer than the usual one has gone
/// through a doorway into the next room and is ignored. A ray that meets
/// nothing goes to the open sky, which takes all sound and returns none.
/// @return All zero where no ray meets anything.
RoomAcoustics estimateRoom(const std::vector<BakeTriangle>& tris, const glm::vec3& probePos);

} // namespace Vestige
