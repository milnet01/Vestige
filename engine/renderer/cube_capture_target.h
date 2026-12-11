// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file cube_capture_target.h
/// @brief Temporary cubemap render target for scene captures from a point
///        (light probes and the SH probe grid).
#pragma once

#include "core/logger.h"
#include "renderer/framebuffer.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <string>

namespace Vestige
{

/// @brief A temporary cubemap colour target with a depth renderbuffer, for
///        capturing the scene from a point. Its GL objects are deleted by destroy() or with it.
class CubeCaptureTarget
{
public:
    CubeCaptureTarget(int faceSize, int mipLevels)
        : m_faceSize(faceSize)
    {
        glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_cubemap);
        glTextureStorage2D(m_cubemap, mipLevels, GL_RGB16F, faceSize, faceSize);
        glCreateFramebuffers(1, &m_fbo);
        glCreateRenderbuffers(1, &m_rbo);
        glNamedRenderbufferStorage(m_rbo, GL_DEPTH_COMPONENT24, faceSize, faceSize);
        glNamedFramebufferRenderbuffer(m_fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_rbo);
        // Placeholder colour attachment (face 0) so completeness can be checked
        // before the capture loop swaps layers.
        glNamedFramebufferTextureLayer(m_fbo, GL_COLOR_ATTACHMENT0, m_cubemap, 0, 0);
    }

    ~CubeCaptureTarget() { destroy(); }
    CubeCaptureTarget(const CubeCaptureTarget&) = delete;
    CubeCaptureTarget& operator=(const CubeCaptureTarget&) = delete;

    GLuint cubemap() const { return m_cubemap; }

    /// @brief Logs an error naming @p what when the framebuffer is incomplete.
    bool isComplete(const char* what) const
    {
        const GLenum status = glCheckNamedFramebufferStatus(m_fbo, GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            Logger::error(std::string(what) + " FBO incomplete — status: "
                + framebufferStatusText(status));
            return false;
        }
        return true;
    }

    /// @brief Binds and clears cubemap face @p face (0-5, GL face order) for
    ///        drawing and returns the view matrix looking out of it from @p eye.
    glm::mat4 beginFace(const glm::vec3& eye, int face) const
    {
        static const glm::vec3 TARGETS[6] = {
            { 1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0,-1, 0}, {0, 0, 1}, {0, 0,-1}
        };
        static const glm::vec3 UPS[6] = {
            {0,-1, 0}, {0,-1, 0}, {0, 0, 1}, {0, 0,-1}, {0,-1, 0}, {0,-1, 0}
        };
        glNamedFramebufferTextureLayer(m_fbo, GL_COLOR_ATTACHMENT0, m_cubemap, 0, face);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, m_faceSize, m_faceSize);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return glm::lookAt(eye, eye + TARGETS[face], UPS[face]);
    }

    /// @brief The 90-degree square projection every face is drawn with.
    static glm::mat4 projection()
    {
        return glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 100.0f);
    }

    void destroy()
    {
        glDeleteTextures(1, &m_cubemap);
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteRenderbuffers(1, &m_rbo);
        m_cubemap = 0;
        m_fbo = 0;
        m_rbo = 0;
    }

private:
    int m_faceSize = 0;
    GLuint m_cubemap = 0;
    GLuint m_fbo = 0;
    GLuint m_rbo = 0;
};

} // namespace Vestige
