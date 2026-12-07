// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file light_probe.cpp
/// @brief Light probe implementation — IBL capture and convolution.
#include "renderer/light_probe.h"
#include "renderer/ibl_capture_sequence.h"
#include "renderer/ibl_prefilter.h"
#include "core/logger.h"


#include <algorithm>

namespace Vestige
{

LightProbe::LightProbe() = default;

LightProbe::~LightProbe()
{
    if (m_cubeVao != 0)    glDeleteVertexArrays(1, &m_cubeVao);
    if (m_cubeVbo != 0)    glDeleteBuffers(1, &m_cubeVbo);
    if (m_captureFbo != 0) glDeleteFramebuffers(1, &m_captureFbo);
    if (m_captureRbo != 0) glDeleteRenderbuffers(1, &m_captureRbo);
    if (m_irradianceMap != 0) glDeleteTextures(1, &m_irradianceMap);
    if (m_prefilterMap != 0)  glDeleteTextures(1, &m_prefilterMap);
}

LightProbe::LightProbe(LightProbe&& other) noexcept
    : m_position(other.m_position)
    , m_influenceAABB(other.m_influenceAABB)
    , m_fadeDistance(other.m_fadeDistance)
    , m_irradianceShader(other.m_irradianceShader)
    , m_prefilterShader(other.m_prefilterShader)
    , m_cubeVao(other.m_cubeVao)
    , m_cubeVbo(other.m_cubeVbo)
    , m_captureFbo(other.m_captureFbo)
    , m_captureRbo(other.m_captureRbo)
    , m_irradianceMap(other.m_irradianceMap)
    , m_prefilterMap(other.m_prefilterMap)
    , m_ready(other.m_ready)
{
    other.m_irradianceShader = nullptr;
    other.m_prefilterShader = nullptr;
    other.m_cubeVao = 0;
    other.m_cubeVbo = 0;
    other.m_captureFbo = 0;
    other.m_captureRbo = 0;
    other.m_irradianceMap = 0;
    other.m_prefilterMap = 0;
    other.m_ready = false;
}

LightProbe& LightProbe::operator=(LightProbe&& other) noexcept
{
    if (this != &other)
    {
        // Destroy own GPU resources
        if (m_cubeVao != 0)    glDeleteVertexArrays(1, &m_cubeVao);
        if (m_cubeVbo != 0)    glDeleteBuffers(1, &m_cubeVbo);
        if (m_captureFbo != 0) glDeleteFramebuffers(1, &m_captureFbo);
        if (m_captureRbo != 0) glDeleteRenderbuffers(1, &m_captureRbo);
        if (m_irradianceMap != 0) glDeleteTextures(1, &m_irradianceMap);
        if (m_prefilterMap != 0)  glDeleteTextures(1, &m_prefilterMap);

        // Transfer all state
        m_position = other.m_position;
        m_influenceAABB = other.m_influenceAABB;
        m_fadeDistance = other.m_fadeDistance;
        m_irradianceShader = other.m_irradianceShader;
        m_prefilterShader = other.m_prefilterShader;
        m_cubeVao = other.m_cubeVao;
        m_cubeVbo = other.m_cubeVbo;
        m_captureFbo = other.m_captureFbo;
        m_captureRbo = other.m_captureRbo;
        m_irradianceMap = other.m_irradianceMap;
        m_prefilterMap = other.m_prefilterMap;
        m_ready = other.m_ready;

        // Zero the source
        other.m_irradianceShader = nullptr;
        other.m_prefilterShader = nullptr;
        other.m_cubeVao = 0;
        other.m_cubeVbo = 0;
        other.m_captureFbo = 0;
        other.m_captureRbo = 0;
        other.m_irradianceMap = 0;
        other.m_prefilterMap = 0;
        other.m_ready = false;
    }
    return *this;
}

void LightProbe::setPosition(const glm::vec3& position) { m_position = position; }
glm::vec3 LightProbe::getPosition() const { return m_position; }

void LightProbe::setInfluenceAABB(const AABB& bounds) { m_influenceAABB = bounds; }
AABB LightProbe::getInfluenceAABB() const { return m_influenceAABB; }

void LightProbe::setFadeDistance(float distance) { m_fadeDistance = std::max(0.01f, distance); }
float LightProbe::getFadeDistance() const { return m_fadeDistance; }

bool LightProbe::initialize(const Shader& irradianceShader, const Shader& prefilterShader)
{
    m_irradianceShader = &irradianceShader;
    m_prefilterShader = &prefilterShader;

    createIblCubeMesh(m_cubeVao, m_cubeVbo);

    // Create capture FBO + depth RBO
    glCreateFramebuffers(1, &m_captureFbo);
    glCreateRenderbuffers(1, &m_captureRbo);

    Logger::debug("Light probe initialized at ("
        + std::to_string(m_position.x) + ", "
        + std::to_string(m_position.y) + ", "
        + std::to_string(m_position.z) + ")");
    return true;
}

void LightProbe::generateFromCubemap(GLuint capturedCubemap)
{
    // initialize() never ran (or failed): nothing to draw with.
    if (m_irradianceShader == nullptr || m_prefilterShader == nullptr || m_captureFbo == 0)
    {
        m_ready = false;
        Logger::error("Light probe IBL not generated: probe is not initialized");
        return;
    }

    // Delete old textures if regenerating
    if (m_irradianceMap != 0) { glDeleteTextures(1, &m_irradianceMap); m_irradianceMap = 0; }
    if (m_prefilterMap != 0)  { glDeleteTextures(1, &m_prefilterMap);  m_prefilterMap = 0; }

    // Wrap the irradiance + prefilter passes in a forward-Z guard; the
    // engine's scene draw runs reverse-Z and `glClipControl` is global
    // state (Phase 10.9 Slice 4 R1).
    // An incomplete capture framebuffer draws nothing; the probe then stays
    // not ready and the scene skips it (3D_E-0874).
    bool ok = false;
    runIblCaptureSequence({
        [&]() { ok = generateIrradiance(capturedCubemap); },
        [&]() { if (ok) { generatePrefilter(capturedCubemap); } },
    });

    m_ready = ok;
    if (!ok)
    {
        Logger::error("Light probe IBL not generated: the irradiance pass failed");
        return;
    }
    Logger::info("Light probe IBL generated (irradiance "
        + std::to_string(IRRADIANCE_RESOLUTION) + "x"
        + std::to_string(IRRADIANCE_RESOLUTION) + ", prefilter "
        + std::to_string(PREFILTER_RESOLUTION) + "x"
        + std::to_string(PREFILTER_RESOLUTION) + " with "
        + std::to_string(MAX_MIP_LEVELS) + " mips)");
}

bool LightProbe::generateIrradiance(GLuint envCubemap)
{
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_irradianceMap);
    glTextureStorage2D(m_irradianceMap, 1, GL_RGB16F,
                       IRRADIANCE_RESOLUTION, IRRADIANCE_RESOLUTION);
    glTextureParameteri(m_irradianceMap, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(m_irradianceMap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_irradianceMap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_irradianceMap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_irradianceMap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    m_irradianceShader->use();
    m_irradianceShader->setMat4("u_projection", iblCaptureProjection());
    glBindTextureUnit(0, envCubemap);
    m_irradianceShader->setInt("u_environmentMap", 0);

    IblFacePassParams pass;
    pass.shader = m_irradianceShader;
    pass.captureFbo = m_captureFbo;
    pass.captureRbo = m_captureRbo;
    pass.target = m_irradianceMap;
    pass.resolution = IRRADIANCE_RESOLUTION;
    pass.drawCube = [this]() { drawIblCube(m_cubeVao); };
    return runIblFacePass(pass);
}

void LightProbe::generatePrefilter(GLuint envCubemap)
{
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_prefilterMap);
    glTextureStorage2D(m_prefilterMap, MAX_MIP_LEVELS, GL_RGB16F,
                       PREFILTER_RESOLUTION, PREFILTER_RESOLUTION);
    glTextureParameteri(m_prefilterMap, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(m_prefilterMap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(m_prefilterMap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_prefilterMap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(m_prefilterMap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    m_prefilterShader->use();
    m_prefilterShader->setMat4("u_projection", iblCaptureProjection());
    m_prefilterShader->setFloat("u_envResolution", static_cast<float>(CAPTURE_RESOLUTION));
    glBindTextureUnit(0, envCubemap);
    m_prefilterShader->setInt("u_environmentMap", 0);

    IblPrefilterParams params;
    params.shader = m_prefilterShader;
    params.captureFbo = m_captureFbo;
    params.captureRbo = m_captureRbo;
    params.prefilterMap = m_prefilterMap;
    params.captureViews = iblCaptureViews();
    params.resolution = PREFILTER_RESOLUTION;
    params.mipLevels = MAX_MIP_LEVELS;
    params.drawCube = [this]() { drawIblCube(m_cubeVao); };
    runIblPrefilterLoop(params);
}

void LightProbe::bindIrradiance(int unit) const
{
    glBindTextureUnit(static_cast<GLuint>(unit), m_irradianceMap);
}

void LightProbe::bindPrefilter(int unit) const
{
    glBindTextureUnit(static_cast<GLuint>(unit), m_prefilterMap);
}

bool LightProbe::containsPoint(const glm::vec3& point) const
{
    return m_influenceAABB.contains(point);
}

float LightProbe::getBlendWeight(const glm::vec3& point) const
{
    if (!m_influenceAABB.contains(point))
    {
        return 0.0f;
    }

    // Compute minimum distance from point to any face of the AABB
    glm::vec3 minDist = point - m_influenceAABB.min;
    glm::vec3 maxDist = m_influenceAABB.max - point;
    float edgeDist = std::min({minDist.x, minDist.y, minDist.z,
                               maxDist.x, maxDist.y, maxDist.z});

    // Fade from 1.0 (deep inside) to 0.0 (at the boundary)
    return glm::clamp(edgeDist / m_fadeDistance, 0.0f, 1.0f);
}

bool LightProbe::isReady() const
{
    return m_ready;
}

} // namespace Vestige
