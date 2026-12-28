// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file hdri_viewer_panel.cpp
/// @brief HDRI viewer panel implementation.
#include "editor/panels/hdri_viewer_panel.h"
#include "editor/dialog_layout.h"
#include "core/logger.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace Vestige
{

// ============================================================================
// Constants
// ============================================================================

static constexpr float MIN_EXPOSURE = -10.0f;
static constexpr float MAX_EXPOSURE = 10.0f;
// One degree short of straight up/down: at 90 the view looks along its own
// up vector and lookAt flips it (as Camera and ModelViewerPanel clamp).
static constexpr float MIN_PITCH = -89.0f;
static constexpr float MAX_PITCH = 89.0f;

// ============================================================================
// Initialization
// ============================================================================

bool HdriViewerPanel::initialize(const std::string& assetPath)
{
    if (m_initialized)
    {
        return true;
    }

    m_assetPath = assetPath;

    // Load equirectangular preview shader
    std::string eqVertPath = assetPath + "/shaders/equirect_preview.vert.glsl";
    std::string eqFragPath = assetPath + "/shaders/equirect_preview.frag.glsl";
    if (!m_equirectShader.loadFromFiles(eqVertPath, eqFragPath))
    {
        Logger::error("[HdriViewer] Failed to load equirect_preview shaders");
        return false;
    }

    // Load skybox shader for cubemap preview
    std::string sbVertPath = assetPath + "/shaders/skybox.vert.glsl";
    std::string sbFragPath = assetPath + "/shaders/skybox.frag.glsl";
    if (!m_skyboxShader.loadFromFiles(sbVertPath, sbFragPath))
    {
        Logger::error("[HdriViewer] Failed to load skybox shaders");
        return false;
    }

    // Create skybox preview FBO
    FramebufferConfig config;
    config.width = m_previewSize;
    config.height = m_previewSize;
    config.samples = 1;
    config.hasColorAttachment = true;
    config.hasDepthAttachment = true;
    config.isFloatingPoint = false;
    m_skyboxFbo = std::make_unique<Framebuffer>(config);

    // Empty VAO for fullscreen triangle
    glGenVertexArrays(1, &m_dummyVao);

    m_initialized = true;
    return true;
}

void HdriViewerPanel::releaseHdri()
{
    m_equirectFbo.reset();
    m_previewSkybox.reset();
    m_equirectTexture.reset();
    m_hdriPath.clear();
    m_environmentStatus.clear();
    m_equirectDirty = true;
}

void HdriViewerPanel::cleanup()
{
    m_skyboxFbo.reset();
    releaseHdri();
    if (m_dummyVao)
    {
        glDeleteVertexArrays(1, &m_dummyVao);
        m_dummyVao = 0;
    }
    m_initialized = false;
}

// ============================================================================
// Open HDRI
// ============================================================================

void HdriViewerPanel::openHdri(const std::string& path, ResourceManager* resources,
                               const EquirectToCubemap* converter)
{
    m_hdriPath = path;
    m_open = true;
    m_skyboxDirty = true;
    m_equirectDirty = true;
    m_environmentStatus.clear();

    // Reset view state
    m_exposure = 0.0f;
    m_previewYaw = 0.0f;
    m_previewPitch = 0.0f;
    m_equirectYaw = 0.0f;
    m_equirectPitch = 0.0f;

    // Load equirectangular texture for flat preview
    if (resources)
    {
        m_equirectTexture = std::make_shared<Texture>();
        if (!m_equirectTexture->loadFromFile(path, true))
        {
            Logger::warning("[HdriViewer] Failed to load HDRI: " + path);
            m_equirectTexture.reset();
        }
    }

    // Convert to cubemap for skybox preview
    m_previewSkybox = std::make_unique<Skybox>();
    if (!m_previewSkybox->loadEquirectangular(path, converter))
    {
        Logger::warning("[HdriViewer] Failed to convert HDRI to cubemap: " + path);
        m_previewSkybox.reset();
    }
}

// ============================================================================
// Setters with clamping
// ============================================================================

void HdriViewerPanel::setExposure(float ev)
{
    m_exposure = std::clamp(ev, MIN_EXPOSURE, MAX_EXPOSURE);
    m_skyboxDirty = true;
    m_equirectDirty = true;
}

void HdriViewerPanel::setPreviewAngles(float yaw, float pitch)
{
    // Wrap yaw to [0, 360)
    m_previewYaw = std::fmod(yaw, 360.0f);
    if (m_previewYaw < 0.0f)
    {
        m_previewYaw += 360.0f;
    }

    m_previewPitch = std::clamp(pitch, MIN_PITCH, MAX_PITCH);
    m_skyboxDirty = true;
}

glm::mat4 HdriViewerPanel::previewView(float yawDeg, float pitchDeg)
{
    const float yawRad = glm::radians(yawDeg);
    const float pitchRad = glm::radians(pitchDeg);
    const float cosPitch = std::cos(pitchRad);
    const glm::vec3 dir(cosPitch * std::sin(yawRad), std::sin(pitchRad),
                        cosPitch * std::cos(yawRad));
    return glm::lookAt(glm::vec3(0.0f), dir, glm::vec3(0.0f, 1.0f, 0.0f));
}

// ============================================================================
// Draw
// ============================================================================

void HdriViewerPanel::draw(Renderer* renderer)
{
    if (!m_open)
    {
        // Closed: free the HDR texture, cubemap and preview FBO, which can
        // be hundreds of megabytes; the Asset Browser reopens the file.
        releaseHdri();
        return;
    }

    if (!beginPanel("HDRI Viewer", &m_open))
    {
        ImGui::End();   // collapsed or on a hidden tab: draw nothing
        return;
    }

    if (!m_equirectTexture || !m_equirectTexture->isLoaded())
    {
        ImGui::TextDisabled("No HDRI loaded. Double-click an .hdr or .exr file in the Asset Browser.");
        ImGui::End();
        return;
    }

    drawControls(renderer);
    ImGui::Separator();

    // Two-column layout: equirect left, skybox preview right
    float totalWidth = ImGui::GetContentRegionAvail().x;
    float skyboxSize = scaledPx(static_cast<float>(m_previewSize));
    float equirectWidth = totalWidth - skyboxSize - scaledPx(16.0f);
    if (equirectWidth < scaledPx(200.0f))
    {
        equirectWidth = totalWidth;
        skyboxSize = 0.0f;
    }

    if (equirectWidth > 0.0f)
    {
        ImGui::BeginChild("##equirect_view", ImVec2(equirectWidth, 0), false);
        drawEquirectPreview();
        ImGui::EndChild();
    }

    if (skyboxSize > 0.0f)
    {
        ImGui::SameLine();
        ImGui::BeginChild("##skybox_view", ImVec2(skyboxSize, skyboxSize + scaledPx(20.0f)), false);
        ImGui::Text("Skybox Preview");
        drawSkyboxPreview();
        ImGui::EndChild();
    }

    ImGui::End();
}

// ============================================================================
// Controls toolbar
// ============================================================================

void HdriViewerPanel::drawControls(Renderer* renderer)
{
    // Exposure slider
    ImGui::Text("Exposure:");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(scaledPx(200.0f));
    float ev = m_exposure;
    if (ImGui::SliderFloat("##exposure", &ev, MIN_EXPOSURE, MAX_EXPOSURE, "%.1f EV",
                           ImGuiSliderFlags_AlwaysClamp))
    {
        setExposure(ev);
    }
    sameLineIfFits(fittedButtonWidth("Reset"));
    if (ImGui::SmallButton("Reset##exp"))
    {
        setExposure(0.0f);
    }

    // Set as Environment button
    if (renderer)
    {
        if (sameLineIfFits(ImGui::GetStyle().ItemSpacing.x + fittedButtonWidth("Set as Scene Environment")))
        {
            ImGui::Spacing();
            ImGui::SameLine();
        }
        if (ImGui::Button("Set as Scene Environment"))
        {
            setAsSceneEnvironment(*renderer);
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Load this HDRI as the scene skybox and generate IBL maps");
        }
    }

    // File info
    if (!m_hdriPath.empty())
    {
        std::string filename = std::filesystem::path(m_hdriPath).filename().string();
        const std::string facts = "| " + filename + " ("
                                  + std::to_string(m_equirectTexture->getWidth()) + "x"
                                  + std::to_string(m_equirectTexture->getHeight()) + ")";
        textBesideIfFits(facts.c_str(), true);
    }

    if (!m_environmentStatus.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "%s",
                           m_environmentStatus.c_str());
    }
}

bool HdriViewerPanel::setAsSceneEnvironment(Renderer& renderer)
{
    if (renderer.loadSkyboxHDRI(m_hdriPath))
    {
        Logger::info("[HdriViewer] Set scene environment: " + m_hdriPath);
        m_environmentStatus.clear();
        return true;
    }
    Logger::warning("[HdriViewer] Could not set scene environment: " + m_hdriPath);
    m_environmentStatus = "Could not set this HDRI as the scene environment (see the log).";
    return false;
}

// ============================================================================
// Equirectangular flat preview
// ============================================================================

void HdriViewerPanel::drawEquirectPreview()
{
    if (!m_equirectTexture || !m_initialized)
    {
        return;
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float imgH = avail.x * 0.5f;  // 2:1 aspect ratio for equirectangular
    if (imgH > avail.y - 10.0f)
    {
        imgH = avail.y - 10.0f;
    }
    float imgW = imgH * 2.0f;

    // ImGui cannot apply a shader, so the exposure-adjusted view is drawn
    // into an FBO (renderEquirectFbo) and shown as an image.
    // Use a simple approach: render equirect with exposure to a temp area
    // Since we need to show it in ImGui, use a small FBO
    int fboW = std::min(static_cast<int>(imgW), 1024);
    int fboH = std::min(static_cast<int>(imgH), 512);
    if (fboW < 64) fboW = 64;
    if (fboH < 64) fboH = 64;

    // Reuse equirect FBO, recreating if size changed
    if (!m_equirectFbo || m_equirectFbo->getWidth() != fboW ||
        m_equirectFbo->getHeight() != fboH)
    {
        m_equirectDirty = true;
        FramebufferConfig config;
        config.width = fboW;
        config.height = fboH;
        config.samples = 1;
        config.hasColorAttachment = true;
        config.hasDepthAttachment = false;
        config.isFloatingPoint = false;
        m_equirectFbo = std::make_unique<Framebuffer>(config);
    }

    // Redraw only when exposure, pan, size or texture changed.
    if (m_equirectDirty)
    {
        renderEquirectFbo(fboW, fboH);
        m_equirectDirty = false;
    }

    // Display the rendered equirect preview
    GLuint texId = m_equirectFbo->getColorAttachmentId();
    ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(texId)),
                  ImVec2(imgW, imgH));

    // Handle drag for rotation
    if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        m_equirectYaw += delta.x * 0.005f;
        m_equirectPitch += delta.y * 0.005f;
        m_equirectPitch = std::clamp(m_equirectPitch,
                                      -glm::radians(90.0f), glm::radians(90.0f));
        m_equirectDirty = true;
    }
}

void HdriViewerPanel::renderEquirectFbo(int fboW, int fboH)
{
    // Save GL state
    GLint prevViewport[4];
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    GLint prevFbo;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLfloat prevClearColor[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClearColor);

    m_equirectFbo->bind();
    glViewport(0, 0, fboW, fboH);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);

    m_equirectShader.use();
    m_equirectShader.setFloat("u_exposure", m_exposure);
    m_equirectShader.setFloat("u_yaw", m_equirectYaw);
    m_equirectShader.setFloat("u_pitch", m_equirectPitch);

    m_equirectTexture->bind(0);
    m_equirectShader.setInt("u_equirectMap", 0);

    glBindVertexArray(m_dummyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);

    // Restore state
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
    if (prevDepthTest == GL_TRUE)
    {
        glEnable(GL_DEPTH_TEST);
    }
    glClearColor(prevClearColor[0], prevClearColor[1],
                 prevClearColor[2], prevClearColor[3]);
}

// ============================================================================
// Skybox mini-viewport
// ============================================================================

void HdriViewerPanel::drawSkyboxPreview()
{
    if (!m_previewSkybox || !m_previewSkybox->hasTexture() || !m_initialized)
    {
        ImGui::TextDisabled("No cubemap available");
        return;
    }

    // Render skybox to FBO
    if (m_skyboxDirty)
    {
        renderSkyboxFbo();
        m_skyboxDirty = false;
    }

    // Display the skybox preview
    GLuint texId = m_skyboxFbo->getColorAttachmentId();
    float size = scaledPx(static_cast<float>(m_previewSize));
    ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(texId)),
                  ImVec2(size, size));

    // Handle orbit drag
    if (ImGui::IsItemHovered())
    {
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            float yaw = m_previewYaw + delta.x * 0.5f;
            float pitch = m_previewPitch + delta.y * 0.5f;
            setPreviewAngles(yaw, pitch);
        }
    }
}

void HdriViewerPanel::renderSkyboxFbo()
{
    if (!m_previewSkybox || !m_skyboxFbo)
    {
        return;
    }

    // Save GL state
    GLint prevViewport[4];
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    GLint prevFbo;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    GLint prevDepthFunc;
    glGetIntegerv(GL_DEPTH_FUNC, &prevDepthFunc);
    const GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLfloat prevClearColor[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, prevClearColor);

    // Bind FBO
    m_skyboxFbo->bind();
    glViewport(0, 0, m_previewSize, m_previewSize);
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    const glm::mat4 view = previewView(m_previewYaw, m_previewPitch);
    glm::mat4 proj = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);

    // Use skybox shader
    m_skyboxShader.use();
    m_skyboxShader.setMat4("u_view", view);
    m_skyboxShader.setMat4("u_projection", proj);
    m_skyboxShader.setBool("u_hasCubemap", true);
    m_skyboxShader.setFloat("u_exposure", m_exposure);

    // Bind the cubemap
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, m_previewSkybox->getTextureId());
    m_skyboxShader.setInt("u_skyboxTexture", 0);

    // Draw skybox (depth test at <=, skybox renders at far plane)
    glDepthFunc(GL_LEQUAL);
    m_previewSkybox->draw();

    // Restore GL state
    glDepthFunc(static_cast<GLenum>(prevDepthFunc));
    if (prevDepthTest != GL_TRUE)
    {
        glDisable(GL_DEPTH_TEST);
    }
    glClearColor(prevClearColor[0], prevClearColor[1],
                 prevClearColor[2], prevClearColor[3]);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
}

} // namespace Vestige
