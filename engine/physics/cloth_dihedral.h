// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cloth_dihedral.h
/// @brief Signed dihedral angle of two triangles sharing an edge, and its
///        exact gradient, for the XPBD bending constraint.
///
/// Shared by ClothSimulator (rest angles and the solve) and the GPU
/// backend's constraint builder; assets/shaders/cloth_dihedral.comp.glsl
/// holds the GLSL copy of the solve. Each backend's solve is pinned by a
/// bent-pair test in tests/test_cloth_dihedral.cpp (ClothDihedralSolve,
/// GpuClothDihedralSolveTest).
#pragma once

#include <glm/glm.hpp>

#include <cmath>

namespace Vestige
{

/// @brief A signed dihedral angle and its gradient for each of the four
///        vertices.
struct DihedralAngle
{
    float angle = 0.0f;   ///< Signed angle between the face normals (radians), in [-pi, pi].
    glm::vec3 grad[4];    ///< d(angle)/d(p0), d(p1), d(p2), d(p3).
    bool valid = false;   ///< False when a triangle or the shared edge is degenerate.
};

/// @brief Signed dihedral angle at the edge p2-p3 between triangle (p0, p2, p3)
///        and triangle (p1, p3, p2), with its exact gradients.
///
/// p0 and p1 are the wing vertices, p2 and p3 the shared edge. The gradients
/// are the bending mode of Bridson, Marino & Fedkiw 2003, "Simulation of
/// Clothing with Folds and Wrinkles" (SCA), section 4: with face normals
/// N1, N2 (area weighted, not normalised) and edge E = p3 - p2,
///     u0 = |E| N1 / |N1|^2,  u1 = |E| N2 / |N2|^2,
///     u2 = (p0-p3).E/|E| N1/|N1|^2 + (p1-p3).E/|E| N2/|N2|^2,
///     u3 = (p2-p0).E/|E| N1/|N1|^2 + (p2-p1).E/|E| N2/|N2|^2.
/// The paper gives d(angle)/dt = sum of u_i . v_i; the angle's sign here is
/// the one these are the exact gradients of (checked against finite
/// differences in tests/test_cloth_dihedral.cpp). The constraint is the angle
/// itself (energy C^2 / 2 alpha), so a compliance means the same angular
/// stiffness per edge whatever the triangle size. A wing's term scales with
/// 1 / (its distance from the edge).
inline DihedralAngle computeDihedralAngle(const glm::vec3& p0, const glm::vec3& p1,
                                          const glm::vec3& p2, const glm::vec3& p3)
{
    DihedralAngle out;
    const glm::vec3 n1 = glm::cross(p2 - p0, p3 - p0);
    const glm::vec3 n2 = glm::cross(p3 - p1, p2 - p1);
    const float lenSq1 = glm::dot(n1, n1);
    const float lenSq2 = glm::dot(n2, n2);
    const glm::vec3 e = p3 - p2;
    const float elen = glm::length(e);
    if (lenSq1 < 1e-14f || lenSq2 < 1e-14f || elen < 1e-7f)
    {
        return out;
    }

    const glm::vec3 m1 = n1 / lenSq1;  // N1 / |N1|^2
    const glm::vec3 m2 = n2 / lenSq2;
    const float invElen = 1.0f / elen;
    const float len1 = std::sqrt(lenSq1);
    const float len2 = std::sqrt(lenSq2);
    const float sinAngle = glm::dot(glm::cross(n2, n1), e) * invElen / (len1 * len2);
    const float cosAngle = glm::dot(n1, n2) / (len1 * len2);
    out.angle = std::atan2(sinAngle, cosAngle);

    out.grad[0] = m1 * elen;
    out.grad[1] = m2 * elen;
    out.grad[2] = m1 * (glm::dot(p0 - p3, e) * invElen) + m2 * (glm::dot(p1 - p3, e) * invElen);
    out.grad[3] = m1 * (glm::dot(p2 - p0, e) * invElen) + m2 * (glm::dot(p2 - p1, e) * invElen);
    out.valid = true;
    return out;
}

/// @brief Default XPBD compliance of the dihedral bending constraint, on both
///        backends. It keeps the drape the cloth had before the exact
///        gradients at the default 0.1 m particle spacing. The old gradients
///        scaled each triangle's term by |N| (twice its area, spacing^2 on a
///        regular grid), so where compliance dominates (alphaTilde much larger
///        than w |gradC|^2) a compliance c acted roughly like c / spacing^2:
///        their default 0.01 is about 1.0 here.
// TODO: revisit via Formula Workbench. Hand-fit by sweep: a 20x20 cloth at 0.1 m
// dropped on a sphere, its edge's mean drop below the sphere's top as a fraction
// of the cloth's side was 0.342 with the old gradients and 0.342 at 1.0.
constexpr float kDefaultDihedralBendCompliance = 1.0f;

/// @brief Wraps an angle difference into [-pi, pi], so a fold that passes
///        through flat-on-itself (+pi to -pi) is corrected the short way.
inline float wrapDihedralAngleDelta(float delta)
{
    constexpr float kPi = 3.14159265358979f;
    if (delta > kPi)
    {
        delta -= 2.0f * kPi;
    }
    else if (delta < -kPi)
    {
        delta += 2.0f * kPi;
    }
    return delta;
}

} // namespace Vestige
