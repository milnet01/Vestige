// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_street.h
/// @brief The market street demo: people walking among stalls (3D_E-1843).
#pragma once

namespace Vestige
{

class DemoFlythrough;
class ResourceManager;
class Scene;

/// @brief Builds a street along X with houses, stalls and a sun, and puts
///        @a peopleCount walking figures in it. They walk while the scene plays,
///        each at a pace of its own.
void buildStreetDemo(Scene& scene, ResourceManager& resources, int peopleCount);

/// @brief The camera path down the street: about 25 seconds, with most of the
///        people in view all the way, so that runs with a different number of
///        them can be compared.
void addStreetFlythrough(DemoFlythrough& flythrough);

} // namespace Vestige
