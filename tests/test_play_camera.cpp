// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_play_camera.cpp
/// @brief 3D_E-1579: Play starts at the scene's active camera and draws
///        through its lens; the editor gets its own back.
#include "editor/panels/first_run_wizard.h"
#include "editor/panels/template_dialog.h"
#include "editor/play_camera.h"
#include "editor/scene_serializer.h"
#include "gl_test_fixture.h"
#include "renderer/cascaded_shadow_map.h"
#include "resource/resource_manager.h"
#include "scene/camera_2d_component.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

using namespace Vestige;

namespace
{

/// A scene whose active camera stands at (4, 5, 6) and looks along +X.
struct CameraScene
{
    Scene scene{"Hall"};
    CameraComponent* lens = nullptr;

    CameraScene()
    {
        Entity* entity = scene.createEntity("Camera");
        entity->transform.position = glm::vec3(4.0f, 5.0f, 6.0f);
        entity->transform.rotation = glm::vec3(0.0f, -90.0f, 0.0f);
        lens = entity->addComponent<CameraComponent>();
        lens->fov = 70.0f;
        lens->nearPlane = 0.5f;
        scene.setActiveCamera(lens);
        scene.update(0.0f);
    }
};

Camera engineCamera()
{
    Camera camera(glm::vec3(0.0f, 1.7f, 0.0f));
    camera.setFov(50.0f);
    return camera;
}

/// A shadow map and a template's meshes need a GL context.
class CameraGlTest : public Vestige::Test::GLTestFixture {};

} // namespace

TEST(PlayCamera, PlayStartsAtTheActiveCameraAndKeepsItsLens_1579)
{
    CameraScene hall;
    Camera camera = engineCamera();
    PlayCamera play;

    EXPECT_TRUE(play.update(&hall.scene, camera));
    EXPECT_NEAR(glm::distance(camera.getPosition(), glm::vec3(4.0f, 5.0f, 6.0f)), 0.0f, 1e-4f);
    EXPECT_NEAR(glm::distance(camera.getFront(), glm::vec3(1.0f, 0.0f, 0.0f)), 0.0f, 1e-4f);
    EXPECT_FLOAT_EQ(camera.getFov(), 70.0f);
    EXPECT_FLOAT_EQ(camera.getLens().nearPlane, 0.5f);

    // The player walks on, and the lens changes under them.
    camera.setPosition(glm::vec3(9.0f, 5.0f, 6.0f));
    hall.lens->fov = 30.0f;
    hall.lens->projectionType = ProjectionType::ORTHOGRAPHIC;
    EXPECT_FALSE(play.update(&hall.scene, camera));
    EXPECT_FLOAT_EQ(camera.getPosition().x, 9.0f) << "the player was put back";
    EXPECT_FLOAT_EQ(camera.getFov(), 30.0f);
    EXPECT_EQ(camera.getLens().projection, ProjectionType::ORTHOGRAPHIC);

    EXPECT_TRUE(play.end(camera)) << "the editor must keep its own view";
    EXPECT_FLOAT_EQ(camera.getFov(), 50.0f);
    EXPECT_EQ(camera.getLens().projection, ProjectionType::PERSPECTIVE);
    EXPECT_FLOAT_EQ(camera.getLens().nearPlane, DEFAULT_NEAR_PLANE);

    EXPECT_TRUE(play.update(&hall.scene, camera)) << "a second Play did not start there";
}

TEST(PlayCamera, WithoutAnActiveCameraNothingChanges_1579)
{
    CameraScene hall;
    hall.scene.setActiveCamera(nullptr);
    Camera camera = engineCamera();
    PlayCamera play;
    EXPECT_FALSE(play.update(&hall.scene, camera));
    EXPECT_FLOAT_EQ(camera.getPosition().y, 1.7f);
    camera.setFov(33.0f);  // the scroll wheel
    EXPECT_FALSE(play.update(&hall.scene, camera));
    EXPECT_FALSE(play.end(camera));
    EXPECT_FLOAT_EQ(camera.getFov(), 33.0f);
}

TEST(PlayCamera, ACameraThatGoesAwayInPlayGivesTheLensBack_1579)
{
    CameraScene hall;
    Camera camera = engineCamera();
    PlayCamera play;
    ASSERT_TRUE(play.update(&hall.scene, camera));
    hall.lens->setEnabled(false);
    EXPECT_FALSE(play.update(&hall.scene, camera));
    EXPECT_FLOAT_EQ(camera.getFov(), 50.0f);
}

TEST(PlayCamera, ASceneLoadedInPlayStartsAtItsOwnCamera_1579)
{
    CameraScene hall;
    Camera camera = engineCamera();
    PlayCamera play;
    ASSERT_TRUE(play.update(&hall.scene, camera));

    camera.setPosition(glm::vec3(9.0f, 5.0f, 6.0f));
    play.sceneLoaded();
    EXPECT_TRUE(play.update(&hall.scene, camera)) << "the player must be moved there too";
    EXPECT_FLOAT_EQ(camera.getPosition().x, 4.0f);
    EXPECT_FALSE(play.update(&hall.scene, camera)) << "it starts once";
    EXPECT_TRUE(play.end(camera));
    EXPECT_FLOAT_EQ(camera.getFov(), 50.0f) << "the engine's own lens was lost";
}

// A file marks the entity; one without the mark, as every older file, loads
// with no active camera.
TEST_F(CameraGlTest, ASceneFileKeepsWhichCameraIsActive_1579)
{
    ResourceManager resources;
    Scene scene("Two cameras");
    scene.createEntity("Camera")->addComponent<CameraComponent>();
    Entity* mast = scene.createEntity("Mast");
    Entity* second = mast->addChild(std::make_unique<Entity>("Camera"));
    auto* camera = second->addComponent<CameraComponent>();
    camera->fov = 33.0f;
    scene.rebuildEntityIndex();

    const auto path = std::filesystem::temp_directory_path()
        / ("vestige_active_camera_" + Vestige::Testing::vestigeTestStamp() + ".scene");
    const auto throughAFile = [&]()
    {
        auto loaded = std::make_unique<Scene>("Loaded");
        EXPECT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);
        EXPECT_TRUE(SceneSerializer::loadScene(*loaded, path, resources).success);
        return loaded;
    };
    EXPECT_EQ(throughAFile()->getActiveCamera(), nullptr);

    scene.setActiveCamera(camera);
    const auto loaded = throughAFile();
    ASSERT_NE(loaded->getActiveCamera(), nullptr);
    EXPECT_FLOAT_EQ(loaded->getActiveCamera()->fov, 33.0f);
    std::filesystem::remove(path);
}

TEST(PlayCamera, ATwoDimensionalSceneKeepsItsOwnCamera_1579)
{
    CameraScene hall;
    hall.scene.createEntity("Camera 2D")->addComponent<Camera2DComponent>();
    hall.scene.update(0.0f);
    Camera camera = engineCamera();
    PlayCamera play;
    EXPECT_FALSE(play.update(&hall.scene, camera));
    EXPECT_FLOAT_EQ(camera.getFov(), 50.0f);
}

TEST(CameraLens, StoredDepthTurnsBackIntoDistance_1579)
{
    CameraLens lens;
    lens.nearPlane = 0.5f;
    lens.farPlane = 200.0f;
    for (const ProjectionType type : {ProjectionType::PERSPECTIVE, ProjectionType::ORTHOGRAPHIC})
    {
        lens.projection = type;
        const glm::mat4 projection = lens.getProjectionMatrix(1.5f);
        const auto depthAt = [&projection](float distance)
        {
            const glm::vec4 clip = projection * glm::vec4(1.0f, 1.0f, -distance, 1.0f);
            return clip.z / clip.w;
        };
        EXPECT_NEAR(depthAt(0.5f), 1.0f, 1e-5f) << "the near plane";
        EXPECT_GE(depthAt(200.0f), -1e-5f) << "the far end is cut off";
        for (const float distance : {0.5f, 3.0f, 120.0f})
        {
            EXPECT_NEAR(viewDepth(depthTerms(projection), depthAt(distance)), distance,
                        distance * 0.01f);
        }
    }
}

// An orthographic view is as wide far away as it is up close.
TEST_F(CameraGlTest, ShadowCascadesCoverAnOrthographicView_1579)
{
    CameraLens lens;
    lens.projection = ProjectionType::ORTHOGRAPHIC;
    lens.orthoSize = 20.0f;
    Camera camera(glm::vec3(0.0f, 10.0f, 0.0f), 0.0f, -45.0f);
    camera.setLens(lens);
    CascadedShadowConfig config;
    config.resolution = 64;  // the depth layers are never drawn here
    CascadedShadowMap shadows(config);
    DirectionalLight sun;
    sun.direction = glm::normalize(glm::vec3(-0.3f, -1.0f, -0.2f));
    shadows.update(sun, camera, 1.5f);

    // A corner of the picture, just inside each cascade's far end.
    const glm::mat4 toWorld = glm::inverse(camera.getViewMatrix());
    for (int i = 0; i < shadows.getCascadeCount(); ++i)
    {
        const float distance = shadows.getCascadeSplit(i) * 0.98f;
        const glm::vec4 corner = toWorld * glm::vec4(29.0f, 19.5f, -distance, 1.0f);
        const glm::vec4 inMap = shadows.getLightSpaceMatrix(i) * corner;
        EXPECT_LE(std::max(std::abs(inMap.x), std::abs(inMap.y)), 1.0f) << "cascade " << i;
    }
}

// Play in a new template must show the template.
TEST_F(CameraGlTest, EachTemplatesCameraLooksAtItsScene_1579)
{
    ResourceManager resources;
    int seen = 0;
    for (const GameTemplateConfig& config : TemplateDialog::getTemplates())
    {
        Scene scene("Template");
        TemplateDialog::applyTemplate(config, &scene, &resources, nullptr);
        scene.update(0.0f);
        const CameraComponent* camera = nullptr;
        scene.forEachEntity([&camera](const Entity& e)
        {
            if (const auto* c = e.getComponent<CameraComponent>())
            {
                camera = c;
            }
        });
        if (!camera)
        {
            continue;  // a 2D template
        }
        ++seen;
        EXPECT_EQ(scene.getActiveCamera(), camera) << config.displayName << ": not ticked";
        const glm::vec3 eye = camera->getWorldPosition();
        EXPECT_GT(eye.y, 0.5f) << config.displayName << ": in the ground";
        const glm::vec3 middle(0.0f, 1.0f, 0.0f);
        const float ahead = glm::dot(middle - eye, camera->getForward());
        EXPECT_GE(ahead, 0.0f) << config.displayName << ": the scene is behind it";
        EXPECT_LT(glm::distance(eye + camera->getForward() * ahead, middle), 2.5f)
            << config.displayName << ": looks past the scene";
    }
    EXPECT_EQ(seen, 6);

    Scene empty("Empty");
    applyEmptyScene(empty, resources);
    EXPECT_NE(empty.getActiveCamera(), nullptr) << "the wizard's empty scene";
}
