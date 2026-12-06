// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_add_component.cpp
/// @brief 3D_E-1055: the Inspector's Add Component list comes from the
///        serialiser registry, and adding one gives the entity the component.
#include <gtest/gtest.h>

#include "audio/audio_source_component.h"
#include "editor/panels/add_component.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/scene.h"

#include <algorithm>

using namespace Vestige;

namespace
{
bool contains(const std::vector<std::string>& v, const std::string& s)
{
    return std::find(v.begin(), v.end(), s) != v.end();
}
}

TEST(AddComponent, ListsRegistryTypesTheEntityLacks)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;

    const auto names = AddComponent::addableNames(*e, resources);
    EXPECT_TRUE(contains(names, "PointLight"));
    EXPECT_TRUE(contains(names, "AudioSource"));
    EXPECT_FALSE(contains(names, "MeshRenderer")) << "needs a mesh; not addable from nothing";
}

TEST(AddComponent, AddingGivesTheEntityTheComponentAndDropsItFromTheList)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;

    ASSERT_TRUE(AddComponent::addByName("PointLight", *e, resources));
    EXPECT_TRUE(e->hasComponent<PointLightComponent>());
    EXPECT_FALSE(contains(AddComponent::addableNames(*e, resources), "PointLight"));
    EXPECT_FALSE(AddComponent::addByName("PointLight", *e, resources)) << "single instance";

    ASSERT_TRUE(AddComponent::addByName("AudioSource", *e, resources));
    EXPECT_TRUE(e->hasComponent<AudioSourceComponent>());
}

TEST(AddComponent, RefusesUnknownAndMeshRenderer)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;
    EXPECT_FALSE(AddComponent::addByName("NoSuchThing", *e, resources));
    EXPECT_FALSE(AddComponent::addByName("MeshRenderer", *e, resources));
}
