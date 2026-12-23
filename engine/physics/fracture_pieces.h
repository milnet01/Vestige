// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file fracture_pieces.h
/// @brief Cuts a drawable mesh into pieces ready to draw and to give a body.
#pragma once

#include "renderer/mesh.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Whether an object can break, or why it cannot.
enum class FractureStatus : std::uint8_t
{
    NotPrepared,      ///< Nothing cut yet.
    Preparing,        ///< Being cut on a worker thread.
    Ready,            ///< Pieces exist; it can break.
    NoMesh,           ///< No mesh, or an empty one.
    TooManyTriangles, ///< More than MAX_FRACTURE_TRIANGLES.
    NotConvex,        ///< The cut handles convex meshes only.
    TooThin           ///< Flat, or cut into fewer than two pieces.
};

/// @brief Most triangles a mesh may have to be cut. The cost grows with their
///        square.
inline constexpr std::size_t MAX_FRACTURE_TRIANGLES = 4096;

/// @brief Most corners in a piece's collision hull.
inline constexpr std::size_t MAX_HULL_CORNERS = 48;

/// @brief What to cut, and how.
struct FractureSource
{
    std::vector<Vertex> vertices;         ///< In mesh space.
    std::vector<std::uint32_t> indices;
    glm::mat3 linear = glm::mat3(1.0f);   ///< The object's size: mesh space to unrotated metres.
    int pieceCount = 8;
    bool separateInside = false;          ///< Cut faces go in their own mesh (own material).
};

/// @brief One piece. Positions are relative to its centre of mass, in metres.
struct FracturePiece
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Vertex> insideVertices;        ///< Empty unless separateInside.
    std::vector<std::uint32_t> insideIndices;
    std::vector<glm::vec3> hull;               ///< The corners, each once, at most MAX_HULL_CORNERS.
    glm::vec3 centroid{0.0f};                  ///< In the object's unrotated space.
    float volume = 0.0f;                       ///< Cubic metres.
};

/// @brief The pieces, or why there are none.
struct FracturePieces
{
    FractureStatus status = FractureStatus::NotPrepared;
    std::vector<FracturePiece> pieces;
};

/// @brief Cuts @p source into pieces. Touches no GPU or engine state, so it
///        may run on a worker thread. The same source always gives the same
///        pieces. Faces of the original surface keep its texture coordinates,
///        colours and smooth normals; cut faces get flat ones, with texture
///        coordinates in metres.
FracturePieces cutIntoPieces(const FractureSource& source);

/// @brief Leaves at most MAX_HULL_CORNERS corners: those that stick out furthest
///        in directions spread evenly over a sphere. A piece of a finely divided
///        sphere has hundreds, and the physics engine builds the hull in the
///        frame of the break.
void thinHull(std::vector<glm::vec3>& hull);

/// @brief The random seed for cutting a mesh: a hash of its corners, the same
///        on every platform.
std::uint32_t fractureSeed(const std::vector<glm::vec3>& positions);

} // namespace Vestige
