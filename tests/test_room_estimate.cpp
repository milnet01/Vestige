// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_room_estimate.cpp
/// @brief 3D_E-1789: a probe finds the size and absorption of the room it
///        stands in, and every impulse response is brought to one level.
#include "audio/ir_level.h"
#include "audio/room_estimate.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Vestige;

namespace
{

void quad(std::vector<BakeTriangle>& out, const glm::vec3& a, const glm::vec3& b,
          const glm::vec3& c, const glm::vec3& d, SurfaceMaterial material)
{
    out.push_back({ a, b, c, material });
    out.push_back({ a, c, d, material });
}

/// A 4×3×5 m room round (0, 1.5, 0) of stone, its floor of @p floor, without
/// the wall at +z.
std::vector<BakeTriangle> roomWithoutEndWall(SurfaceMaterial floor)
{
    constexpr SurfaceMaterial STONE = SurfaceMaterial::Stone;
    std::vector<BakeTriangle> t;
    quad(t, {-2, 0, -2.5f}, {2, 0, -2.5f}, {2, 0, 2.5f}, {-2, 0, 2.5f}, floor);
    quad(t, {-2, 3, -2.5f}, {2, 3, -2.5f}, {2, 3, 2.5f}, {-2, 3, 2.5f}, STONE);
    quad(t, {-2, 0, -2.5f}, {2, 0, -2.5f}, {2, 3, -2.5f}, {-2, 3, -2.5f}, STONE);
    quad(t, {-2, 0, -2.5f}, {-2, 3, -2.5f}, {-2, 3, 2.5f}, {-2, 0, 2.5f}, STONE);
    quad(t, {2, 0, -2.5f}, {2, 3, -2.5f}, {2, 3, 2.5f}, {2, 0, 2.5f}, STONE);
    return t;
}

/// The same room with its end wall, solid but for a 1.2×2.1 m doorway if asked.
std::vector<BakeTriangle> room(SurfaceMaterial floor, bool doorway = false)
{
    constexpr SurfaceMaterial STONE = SurfaceMaterial::Stone;
    std::vector<BakeTriangle> t = roomWithoutEndWall(floor);
    if (!doorway)
    {
        quad(t, {-2, 0, 2.5f}, {2, 0, 2.5f}, {2, 3, 2.5f}, {-2, 3, 2.5f}, STONE);
        return t;
    }
    quad(t, {-2, 0, 2.5f}, {-0.6f, 0, 2.5f}, {-0.6f, 3, 2.5f}, {-2, 3, 2.5f}, STONE);
    quad(t, {0.6f, 0, 2.5f}, {2, 0, 2.5f}, {2, 3, 2.5f}, {0.6f, 3, 2.5f}, STONE);
    quad(t, {-0.6f, 2.1f, 2.5f}, {0.6f, 2.1f, 2.5f}, {0.6f, 3, 2.5f}, {-0.6f, 3, 2.5f}, STONE);
    return t;
}

const glm::vec3 PROBE(0.4f, 1.7f, -0.3f);

} // namespace

TEST(RoomEstimate, AClosedRoomIsMeasured)
{
    const RoomAcoustics r = estimateRoom(room(SurfaceMaterial::Stone), PROBE);
    EXPECT_NEAR(r.volumeM3, 60.0f, 3.0f);
    EXPECT_NEAR(r.surfaceM2, 94.0f, 5.0f);
    EXPECT_NEAR(r.absorptionM2, 94.0f * 0.03f, 0.2f);
}

TEST(RoomEstimate, EachSurfaceAbsorbsByItsMaterial)
{
    const RoomAcoustics r = estimateRoom(room(SurfaceMaterial::Cloth), PROBE);
    EXPECT_NEAR(r.absorptionM2, 74.0f * 0.03f + 20.0f * 0.55f, 1.0f);
}

TEST(RoomEstimate, ADoorwayDoesNotAddTheNextRoom)
{
    std::vector<BakeTriangle> t = room(SurfaceMaterial::Stone, true);
    // The hall beyond the door ends 30 m on.
    quad(t, {-10, 0, 32.5f}, {10, 0, 32.5f}, {10, 8, 32.5f}, {-10, 8, 32.5f}, SurfaceMaterial::Stone);
    quad(t, {-10, 0, 2.5f}, {10, 0, 2.5f}, {10, 0, 32.5f}, {-10, 0, 32.5f}, SurfaceMaterial::Stone);
    const RoomAcoustics r = estimateRoom(t, PROBE);
    EXPECT_NEAR(r.volumeM3, 60.0f, 9.0f);
    EXPECT_NEAR(sabineRt60(r), 3.4f, 0.7f);
}

TEST(RoomEstimate, TheOpenSkyAbsorbs)
{
    const float closed = sabineRt60(estimateRoom(room(SurfaceMaterial::Stone), PROBE));
    const RoomAcoustics open = estimateRoom(roomWithoutEndWall(SurfaceMaterial::Stone), PROBE);
    EXPECT_LT(sabineRt60(open), 0.4f * closed);
    EXPECT_GT(sabineRt60(open), 0.0f);

    const RoomAcoustics nothing = estimateRoom({}, PROBE);
    EXPECT_FLOAT_EQ(nothing.volumeM3, 0.0f);
    EXPECT_FLOAT_EQ(sabineRt60(nothing), 0.0f);
}

TEST(IrLevel, AnyResponseComesOutAtUnitEnergy)
{
    // The louder of two channels sets the level; their balance stays.
    for (const int level : {30, 30000})
    {
        std::vector<std::int16_t> pcm;
        for (int i = 0; i < 1000; ++i)
        {
            const int s = (i % 7 - 3) * level / 3;
            pcm.push_back(static_cast<std::int16_t>(s));
            pcm.push_back(static_cast<std::int16_t>(s / 2));
        }
        const std::vector<float> out = irAtUnitEnergy(pcm, 2);
        ASSERT_EQ(out.size(), pcm.size());
        double left = 0.0;
        double right = 0.0;
        for (std::size_t i = 0; i < out.size(); i += 2)
        {
            left += static_cast<double>(out[i]) * static_cast<double>(out[i]);
            right += static_cast<double>(out[i + 1]) * static_cast<double>(out[i + 1]);
        }
        EXPECT_NEAR(left, 1.0, 1e-3) << "a file at level " << level;
        EXPECT_NEAR(right, 0.25, 1e-2);
    }
    const std::vector<float> silent = irAtUnitEnergy(std::vector<std::int16_t>(10, 0), 1);
    EXPECT_TRUE(std::all_of(silent.begin(), silent.end(), [](float s) { return s == 0.0f; }));
    EXPECT_TRUE(irAtUnitEnergy({}, 1).empty());
}
