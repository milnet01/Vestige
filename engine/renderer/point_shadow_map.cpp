// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file point_shadow_map.cpp
/// @brief Point light shadow map implementation (depth cubemap).
#include "renderer/point_shadow_map.h"
#include "renderer/framebuffer.h"
#include "core/logger.h"

#include <glm/gtc/matrix_transform.hpp>

#include <string>

namespace Vestige
{

PointShadowMap::PointShadowMap(const PointShadowConfig& config)
    : m_config(config)
{
    int res = config.resolution;

    // Create depth cubemap texture — DSA
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_depthCubemap);
    glTextureStorage2D(m_depthCubemap, 1, GL_DEPTH_COMPONENT24, res, res);
    glTextureParameteri(m_depthCubemap, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTextureParameteri(m_depthCubemap, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_depthCubemap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_depthCubemap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_depthCubemap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    // RSM flux colour cubemap, only when a consumer wants it. Phase 13 G1:
    // holds albedo·light-radiance·max(0,N·L)·attenuation for the surface
    // closest to the light, for the world-space GI inject pass. RGBA16F
    // because flux is HDR.
    if (config.writeFlux)
    {
        glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_fluxCubemap);
        glTextureStorage2D(m_fluxCubemap, 1, GL_RGBA16F, res, res);
        glTextureParameteri(m_fluxCubemap, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTextureParameteri(m_fluxCubemap, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(m_fluxCubemap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(m_fluxCubemap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTextureParameteri(m_fluxCubemap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }

    // Create FBO — DSA
    glCreateFramebuffers(1, &m_fbo);
    // Attach entire cubemap (all 6 faces) for completeness check; the specific
    // face is re-pointed per face in beginFace(). Depth-only without flux: the
    // casters' colour output is then discarded (linear depth still written).
    glNamedFramebufferTexture(m_fbo, GL_DEPTH_ATTACHMENT, m_depthCubemap, 0);
    if (m_fluxCubemap != 0)
    {
        glNamedFramebufferTexture(m_fbo, GL_COLOR_ATTACHMENT0, m_fluxCubemap, 0);
        glNamedFramebufferDrawBuffer(m_fbo, GL_COLOR_ATTACHMENT0);
    }
    else
    {
        glNamedFramebufferDrawBuffer(m_fbo, GL_NONE);
    }
    glNamedFramebufferReadBuffer(m_fbo, GL_NONE);

    GLenum status = glCheckNamedFramebufferStatus(m_fbo, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        Logger::error("Point shadow map FBO incomplete: "
            + framebufferStatusText(status));
    }

    // Pre-compute the projection matrix (90 degree FOV for cube faces)
    m_shadowProjection = glm::perspective(
        glm::radians(90.0f), 1.0f, config.nearPlane, config.farPlane);

    Logger::info("Point shadow map initialized: "
        + std::to_string(res) + "x" + std::to_string(res) + " per face");
}

PointShadowMap::~PointShadowMap()
{
    if (m_fbo != 0)
    {
        glDeleteFramebuffers(1, &m_fbo);
    }
    if (m_depthCubemap != 0)
    {
        glDeleteTextures(1, &m_depthCubemap);
    }
    if (m_fluxCubemap != 0)
    {
        glDeleteTextures(1, &m_fluxCubemap);
    }
}

PointShadowMap::PointShadowMap(PointShadowMap&& other) noexcept
    : m_config(other.m_config)
    , m_fbo(other.m_fbo)
    , m_depthCubemap(other.m_depthCubemap)
    , m_fluxCubemap(other.m_fluxCubemap)
    , m_shadowProjection(other.m_shadowProjection)
{
    for (int i = 0; i < 6; i++)
    {
        m_lightSpaceMatrices[i] = other.m_lightSpaceMatrices[i];
        m_faceSignatures[i] = other.m_faceSignatures[i];
        m_faceDrawn[i] = other.m_faceDrawn[i];
        other.m_faceDrawn[i] = false;
    }
    other.m_fbo = 0;
    other.m_depthCubemap = 0;
    other.m_fluxCubemap = 0;
}

PointShadowMap& PointShadowMap::operator=(PointShadowMap&& other) noexcept
{
    if (this != &other)
    {
        // Destroy own GPU resources
        if (m_fbo != 0)
        {
            glDeleteFramebuffers(1, &m_fbo);
        }
        if (m_depthCubemap != 0)
        {
            glDeleteTextures(1, &m_depthCubemap);
        }
        if (m_fluxCubemap != 0)
        {
            glDeleteTextures(1, &m_fluxCubemap);
        }

        // Transfer all state
        m_config = other.m_config;
        m_fbo = other.m_fbo;
        m_depthCubemap = other.m_depthCubemap;
        m_fluxCubemap = other.m_fluxCubemap;
        m_shadowProjection = other.m_shadowProjection;
        for (int i = 0; i < 6; i++)
        {
            m_lightSpaceMatrices[i] = other.m_lightSpaceMatrices[i];
            m_faceSignatures[i] = other.m_faceSignatures[i];
            m_faceDrawn[i] = other.m_faceDrawn[i];
            other.m_faceDrawn[i] = false;
        }

        // Zero the source
        other.m_fbo = 0;
        other.m_depthCubemap = 0;
        other.m_fluxCubemap = 0;
    }
    return *this;
}

void PointShadowMap::update(const glm::vec3& lightPos)
{
    // 6 view matrices: +X, -X, +Y, -Y, +Z, -Z
    m_lightSpaceMatrices[0] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3( 1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    m_lightSpaceMatrices[1] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    m_lightSpaceMatrices[2] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3( 0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    m_lightSpaceMatrices[3] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3( 0.0f,-1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f));
    m_lightSpaceMatrices[4] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3( 0.0f, 0.0f, 1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    m_lightSpaceMatrices[5] = m_shadowProjection * glm::lookAt(lightPos,
        lightPos + glm::vec3( 0.0f, 0.0f,-1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
}

void PointShadowMap::beginFace(int face)
{
    if (face < 0 || face >= 6)
    {
        Logger::error("PointShadowMap::beginFace — face index out of range: "
            + std::to_string(face));
        return;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    glNamedFramebufferTextureLayer(m_fbo, GL_DEPTH_ATTACHMENT,
        m_depthCubemap, 0, face);
    glViewport(0, 0, m_config.resolution, m_config.resolution);
    if (m_fluxCubemap != 0)
    {
        glNamedFramebufferTextureLayer(m_fbo, GL_COLOR_ATTACHMENT0,
            m_fluxCubemap, 0, face);
        // Clear flux to zero (RGB=0 no bounce, A=0 marks "no geometry"); DSA
        // clear leaves the global glClearColor state untouched.
        static const float kZeroFlux[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        glClearNamedFramebufferfv(m_fbo, GL_COLOR, 0, kZeroFlux);
    }
    glClear(GL_DEPTH_BUFFER_BIT);
}

void PointShadowMap::endFace()
{
    // FBO stays bound between faces — caller unbinds after all faces are done
}

void PointShadowMap::bindShadowTexture(int textureUnit) const
{
    glBindTextureUnit(static_cast<GLuint>(textureUnit), m_depthCubemap);
}

const glm::mat4& PointShadowMap::getLightSpaceMatrix(int face) const
{
    if (face < 0 || face >= 6)
    {
        Logger::error("PointShadowMap::getLightSpaceMatrix — face index out of range: "
            + std::to_string(face));
        static const glm::mat4 identity(1.0f);
        return identity;
    }
    return m_lightSpaceMatrices[face];
}

const PointShadowConfig& PointShadowMap::getConfig() const
{
    return m_config;
}

bool PointShadowMap::isFaceCurrent(int face, uint64_t signature) const
{
    if (face < 0 || face >= 6)
    {
        return false;
    }
    return m_faceDrawn[face] && m_faceSignatures[face] == signature;
}

void PointShadowMap::markFaceDrawn(int face, uint64_t signature)
{
    if (face < 0 || face >= 6)
    {
        return;
    }
    m_faceDrawn[face] = true;
    m_faceSignatures[face] = signature;
}

} // namespace Vestige
