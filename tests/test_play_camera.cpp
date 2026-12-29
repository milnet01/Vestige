// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_play_camera.cpp
/// @brief 3D_E-1579: Play starts at the scene's active camera and draws
///        through its lens; the editor gets its own back.
#include "editor/panels/template_dialog.h"
#include "editor/play_camera.h"
#include "gl_test_fixture.h"
#include "renderer/cascaded_shadow_map.h"
#include "resource/resource_manager.h"
#include "scene/camera_2d_component.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

#include <algorithm>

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

// Ticking Active Camera on a template's camera must show the template.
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
        const glm::vec3 eye = camera->getWorldPosition();
        EXPECT_GT(eye.y, 0.5f) << config.displayName << ": in the ground";
        const glm::vec3 middle(0.0f, 1.0f, 0.0f);
        const float ahead = glm::dot(middle - eye, camera->getForward());
        EXPECT_GE(ahead, 0.0f) << config.displayName << ": the scene is behind it";
        EXPECT_LT(glm::distance(eye + camera->getForward() * ahead, middle), 2.5f)
            << config.displayName << ": looks past the scene";
    }
    EXPECT_EQ(seen, 6);
}
