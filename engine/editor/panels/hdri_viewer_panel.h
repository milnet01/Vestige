// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file hdri_viewer_panel.h
/// @brief HDRI viewer panel — equirectangular preview, skybox mini-viewport,
///        exposure control, and one-click scene environment setting.
#pragma once

#include "editor/panels/i_panel.h"
#include "renderer/framebuffer.h"
#include "renderer/shader.h"
#include "renderer/skybox.h"
#include "renderer/texture.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <memory>
#include <string>

namespace Vestige
{

class Renderer;
class ResourceManager;

/// @brief Panel for previewing HDRI environment maps with exposure control,
///        skybox mini-viewport, and one-click scene environment setting.
class HdriViewerPanel : public IPanel
{
public:
    const char* displayName() const override { return "HDRI Viewer"; }

    /// @brief Initializes shaders and FBO for the HDRI viewer.
    /// @param assetPath Base path for shader loading.
    /// @return True if initialization succeeded.
    bool initialize(const std::string& assetPath);

    /// @brief Draws the HDRI viewer panel.
    /// @param renderer Renderer for "Set as Environment" functionality. May be nullptr.
    void draw(Renderer* renderer);

    /// @brief Opens an HDRI file for viewing.
    /// @param path File path to the equirectangular HDRI image.
    /// @param resources ResourceManager for texture loading.
    void openHdri(const std::string& path, ResourceManager* resources,
                  const EquirectToCubemap* converter = nullptr);

    /// @brief Releases GPU resources.
    void cleanup();

    /// @brief Loads the open HDRI as the scene skybox and IBL source. On
    ///        failure the panel shows a warning (environmentStatus()).
    bool setAsSceneEnvironment(Renderer& renderer);

    /// @brief The last "Set as Scene Environment" failure, empty otherwise.
    const std::string& environmentStatus() const { return m_environmentStatus; }

    /// @brief True while an HDRI's texture or cubemap is held in GPU memory.
    bool hasHdriResources() const { return m_equirectTexture || m_previewSkybox || m_equirectFbo; }

    bool isOpen() const override { return m_open; }
    void setOpen(bool open) override { m_open = open; }

    // --- Accessors for testing ---

    float getExposure() const { return m_exposure; }
    void setExposure(float ev);

    float getPreviewYaw() const { return m_previewYaw; }
    float getPreviewPitch() const { return m_previewPitch; }
    void setPreviewAngles(float yaw, float pitch);

    /// @brief The cubemap preview's view matrix, looking out from the origin
    ///        at @a yawDeg / @a pitchDeg (degrees).
    static glm::mat4 previewView(float yawDeg, float pitchDeg);

private:
    void drawEquirectPreview();
    void drawSkyboxPreview();
    void drawControls(Renderer* renderer);
    void renderSkyboxFbo();
    void renderEquirectFbo(int fboW, int fboH);
    /// Frees the HDRI's texture, cubemap and preview FBO (on close).
    void releaseHdri();

    bool m_open = false;
    bool m_initialized = false;
    bool m_skyboxDirty = true;
    bool m_equirectDirty = true;   ///< Flat preview needs redrawing.
    std::string m_environmentStatus;

    // HDRI source
    std::string m_hdriPath;
    std::shared_ptr<Texture> m_equirectTexture;

    // Skybox preview
    std::unique_ptr<Skybox> m_previewSkybox;
    std::unique_ptr<Framebuffer> m_skyboxFbo;
    std::unique_ptr<Framebuffer> m_equirectFbo;  ///< FBO for equirect preview with exposure
    Shader m_skyboxShader;
    int m_previewSize = 256;

    // Equirectangular preview shader
    Shader m_equirectShader;
    GLuint m_dummyVao = 0;

    // View state
    float m_exposure = 0.0f;       ///< EV stops
    float m_previewYaw = 0.0f;     ///< Degrees
    float m_previewPitch = 0.0f;   ///< Degrees

    // Equirect view pan
    float m_equirectYaw = 0.0f;    ///< Radians
    float m_equirectPitch = 0.0f;  ///< Radians

    std::string m_assetPath;
};

} // namespace Vestige
