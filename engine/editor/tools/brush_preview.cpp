// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file brush_preview.cpp
/// @brief BrushPreviewRenderer implementation — circle decal overlay.
#include "editor/tools/brush_preview.h"
#include "core/logger.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <vector>

namespace Vestige
{

BrushPreviewRenderer::~BrushPreviewRenderer()
{
    shutdown();
}

bool BrushPreviewRenderer::init(const std::string& assetPath)
{
    if (m_initialized)
    {
        return true;
    }

    if (!m_shader.loadFromFiles(assetPath + "/shaders/brush_preview.vert.glsl",
                                assetPath + "/shaders/brush_preview.frag.glsl"))
    {
        Logger::error("Failed to load brush preview shaders");
        return false;
    }

    createCircleGeometry();

    m_initialized = true;
    return true;
}

void BrushPreviewRenderer::shutdown()
{
    m_vao.reset();
    m_vbo.reset();
    m_initialized = false;
}

glm::mat4 BrushPreviewRenderer::buildModelMatrix(const glm::vec3& center,
                                                const glm::vec3& normal, float radius)
{
    glm::mat4 model = glm::translate(glm::mat4(1.0f), center);

    // Tilt the ring (built on the XZ plane, y-up) onto the surface normal.
    const float len = glm::length(normal);
    if (std::isfinite(len) && len > 1e-4f)
    {
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        const glm::vec3 n = normal / len;
        const float cosAngle = glm::clamp(glm::dot(up, n), -1.0f, 1.0f);
        glm::vec3 axis = glm::cross(up, n);
        if (glm::length(axis) > 1e-5f)
        {
            model *= glm::mat4_cast(glm::angleAxis(std::acos(cosAngle), glm::normalize(axis)));
        }
        else if (cosAngle < 0.0f)
        {
            // Pointing straight down: flip about X.
            model *= glm::mat4_cast(glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
        }
    }

    return glm::scale(model, glm::vec3(radius));
}

void BrushPreviewRenderer::render(const glm::vec3& center, const glm::vec3& normal,
                                   float radius, const glm::mat4& viewProjection,
                                   bool isEraser)
{
    if (!m_initialized)
    {
        return;
    }

    const glm::mat4 model = buildModelMatrix(center, normal, radius);

    glm::vec3 color = isEraser ? glm::vec3(0.9f, 0.2f, 0.2f) : glm::vec3(0.2f, 0.9f, 0.3f);

    m_shader.use();
    m_shader.setMat4("u_mvp", viewProjection * model);
    m_shader.setVec3("u_color", color);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    glBindVertexArray(m_vao);
    glDrawArrays(GL_LINE_LOOP, 0, m_vertexCount);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
}

void BrushPreviewRenderer::createCircleGeometry()
{
    // Circle outline on the XZ plane (y=0.01 slight offset above ground)
    const int segments = 64;
    std::vector<glm::vec3> vertices;
    vertices.reserve(segments);

    for (int i = 0; i < segments; ++i)
    {
        float angle = static_cast<float>(i) / static_cast<float>(segments) * glm::two_pi<float>();
        vertices.push_back(glm::vec3(std::cos(angle), 0.01f, std::sin(angle)));
    }

    m_vertexCount = segments;

    m_vao.create();
    m_vbo.create();

    // Upload data (immutable, static)
    glNamedBufferStorage(m_vbo, static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)),
                         vertices.data(), 0);

    // Bind VBO to VAO binding point 0
    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, sizeof(glm::vec3));

    // Attribute 0: vec3 position at binding 0
    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_vao, 0, 0);
}

} // namespace Vestige
