// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ibl_prefilter.cpp
/// @brief Shared cube mesh, views, face pass and prefilter loop for IBL captures.
#include "renderer/ibl_prefilter.h"
#include "renderer/framebuffer.h"
#include "renderer/scoped_cull_face.h"
#include "core/logger.h"

#include <glm/gtc/matrix_transform.hpp>

#include <string>

namespace Vestige
{

namespace
{

// Inward-facing unit cube around the origin: 12 triangles, position only.
constexpr float CUBE_VERTICES[] = {
    -1.0f,  1.0f, -1.0f,  -1.0f, -1.0f, -1.0f,   1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,   1.0f,  1.0f, -1.0f,  -1.0f,  1.0f, -1.0f,
    -1.0f, -1.0f,  1.0f,  -1.0f,  1.0f,  1.0f,   1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,   1.0f, -1.0f,  1.0f,  -1.0f, -1.0f,  1.0f,
    -1.0f,  1.0f,  1.0f,  -1.0f,  1.0f, -1.0f,  -1.0f, -1.0f, -1.0f,
    -1.0f, -1.0f, -1.0f,  -1.0f, -1.0f,  1.0f,  -1.0f,  1.0f,  1.0f,
     1.0f,  1.0f, -1.0f,   1.0f,  1.0f,  1.0f,   1.0f, -1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,   1.0f, -1.0f, -1.0f,   1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f,  1.0f,   1.0f,  1.0f,  1.0f,   1.0f,  1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,  -1.0f,  1.0f, -1.0f,  -1.0f,  1.0f,  1.0f,
    -1.0f, -1.0f, -1.0f,   1.0f, -1.0f, -1.0f,   1.0f, -1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,  -1.0f, -1.0f,  1.0f,  -1.0f, -1.0f, -1.0f,
};

constexpr GLsizei CUBE_VERTEX_COUNT = 36;

} // namespace

const glm::mat4* iblCaptureViews()
{
    static const glm::mat4 views[6] = {
        glm::lookAt(glm::vec3(0.0f), glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        glm::lookAt(glm::vec3(0.0f), glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        glm::lookAt(glm::vec3(0.0f), glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)),
        glm::lookAt(glm::vec3(0.0f), glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)),
        glm::lookAt(glm::vec3(0.0f), glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
        glm::lookAt(glm::vec3(0.0f), glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
    };
    return views;
}

glm::mat4 iblCaptureProjection()
{
    // 90 degrees so each face sees exactly its sixth of the sphere. The cube's
    // corners are sqrt(3) from the origin; any far plane past that captures
    // the same image, and the nearer one keeps the depth range tight.
    return glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);
}

void createIblCubeMesh(GLuint& vao, GLuint& vbo)
{
    glCreateBuffers(1, &vbo);
    glNamedBufferStorage(vbo, sizeof(CUBE_VERTICES), CUBE_VERTICES, 0);

    glCreateVertexArrays(1, &vao);
    glVertexArrayVertexBuffer(vao, 0, vbo, 0, 3 * sizeof(float));
    glEnableVertexArrayAttrib(vao, 0);
    glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(vao, 0, 0);
}

void drawIblCube(GLuint vao)
{
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, CUBE_VERTEX_COUNT);
    glBindVertexArray(0);
}

namespace
{

/// Attaches `rbo` (sized `resolution`) as depth and face 0 of mip 0 of
/// `target` as colour, then checks completeness once, before a loop swaps layers.
/// @return False when the framebuffer is incomplete (logged).
bool prepareCaptureFramebuffer(GLuint fbo, GLuint rbo, GLuint target, int resolution)
{
    glNamedRenderbufferStorage(rbo, GL_DEPTH_COMPONENT24, resolution, resolution);
    glNamedFramebufferRenderbuffer(fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbo);
    glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, target, 0, 0);
    const GLenum status = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        Logger::error("IBL capture framebuffer incomplete — status: "
            + framebufferStatusText(status));
        return false;
    }
    return true;
}

/// Draws `drawCube` once into each face of `mip` of `target`, with that
/// face's view. The capture FBO is bound and the viewport set by the caller.
void drawEachFace(const Shader& shader, GLuint fbo, GLuint target, int mip,
                  const std::function<void()>& drawCube)
{
    const glm::mat4* views = iblCaptureViews();
    for (int face = 0; face < 6; face++)
    {
        shader.setMat4("u_view", views[face]);
        glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, target, mip, face);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        if (drawCube) drawCube();
    }
}

} // namespace

bool runIblFacePass(const IblFacePassParams& params)
{
    if (!prepareCaptureFramebuffer(params.captureFbo, params.captureRbo,
                                   params.target, params.resolution))
    {
        return false;
    }

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);

    glBindFramebuffer(GL_FRAMEBUFFER, params.captureFbo);
    glViewport(0, 0, params.resolution, params.resolution);
    // The cube is drawn from inside: no culling, and the caller's state back after.
    ScopedCullFace cullGuard{false};

    drawEachFace(*params.shader, params.captureFbo, params.target, 0, params.drawCube);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return true;
}

bool runIblPrefilterLoop(const IblPrefilterParams& params)
{
    if (!prepareCaptureFramebuffer(params.captureFbo, params.captureRbo,
                                   params.prefilterMap, params.resolution))
    {
        return false;
    }

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);

    glBindFramebuffer(GL_FRAMEBUFFER, params.captureFbo);
    ScopedCullFace cullGuard{false};

    for (int mip = 0; mip < params.mipLevels; mip++)
    {
        int mipWidth = params.resolution >> mip;
        int mipHeight = params.resolution >> mip;
        if (mipWidth < 1) mipWidth = 1;
        if (mipHeight < 1) mipHeight = 1;

        glNamedRenderbufferStorage(params.captureRbo, GL_DEPTH_COMPONENT24,
                                   mipWidth, mipHeight);
        glViewport(0, 0, mipWidth, mipHeight);

        float roughness = static_cast<float>(mip)
                        / static_cast<float>(params.mipLevels - 1);
        params.shader->setFloat("u_roughness", roughness);

        drawEachFace(*params.shader, params.captureFbo, params.prefilterMap, mip,
                     params.drawCube);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return true;
}

} // namespace Vestige
