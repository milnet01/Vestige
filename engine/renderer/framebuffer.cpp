// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file framebuffer.cpp
/// @brief Framebuffer implementation — manages OpenGL FBO lifecycle.
#include "renderer/framebuffer.h"
#include "core/logger.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace Vestige
{

namespace
{

const GLenum kDrawBuffers[Framebuffer::MAX_COLOR_ATTACHMENTS] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};

/// The format of every depth attachment, texture or renderbuffer: OpenGL only
/// copies depth between equal formats. No stencil, as nothing drawn into a
/// Framebuffer's own depth uses one.
constexpr GLenum kDepthFormat = GL_DEPTH_COMPONENT24;

/// The FramebufferConfig flag for each MRT slot, for error messages.
const char* const kSlotFlagNames[Framebuffer::MAX_COLOR_ATTACHMENTS] = {"", "secondColorAttachment", "thirdColorAttachment",
                                       "fourthColorAttachment"};

} // namespace

Framebuffer::Framebuffer(const FramebufferConfig& config)
    : m_config(config)
{
    create();
}

Framebuffer::~Framebuffer()
{
    cleanup();
}

Framebuffer::Framebuffer(Framebuffer&& other) noexcept
    : m_config(other.m_config)
    , m_fboId(other.m_fboId)
    , m_colorAttachments(other.m_colorAttachments)
    , m_depthAttachment(other.m_depthAttachment)
    , m_isDepthRenderbuffer(other.m_isDepthRenderbuffer)
    , m_isComplete(other.m_isComplete)
{
    other.m_fboId = 0;
    other.m_colorAttachments.fill(0);
    other.m_depthAttachment = 0;
    other.m_isComplete = false;
}

Framebuffer& Framebuffer::operator=(Framebuffer&& other) noexcept
{
    if (this != &other)
    {
        cleanup();
        m_config = other.m_config;
        m_fboId = other.m_fboId;
        m_colorAttachments = other.m_colorAttachments;
        m_depthAttachment = other.m_depthAttachment;
        m_isDepthRenderbuffer = other.m_isDepthRenderbuffer;
        m_isComplete = other.m_isComplete;
        other.m_fboId = 0;
        other.m_colorAttachments.fill(0);
        other.m_depthAttachment = 0;
        other.m_isComplete = false;
    }
    return *this;
}

void Framebuffer::bind()
{
    if (!m_isComplete)
    {
        Logger::error("Framebuffer::bind — binding incomplete FBO (id="
            + std::to_string(m_fboId) + ")");
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboId);
    glViewport(0, 0, m_config.width, m_config.height);
}

void Framebuffer::unbind()
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::resolve(Framebuffer& destination)
{
    glBlitNamedFramebuffer(m_fboId, destination.getId(),
        0, 0, m_config.width, m_config.height,
        0, 0, destination.getWidth(), destination.getHeight(),
        GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

void Framebuffer::resize(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return;
    }

    m_config.width = width;
    m_config.height = height;
    cleanup();
    create();
}

void Framebuffer::bindColorTexture(int textureUnit, int attachmentIndex)
{
    if (textureUnit < 0 || textureUnit > 31)
    {
        Logger::error("Framebuffer::bindColorTexture — invalid texture unit: "
            + std::to_string(textureUnit));
        return;
    }
    if (attachmentIndex >= 1 && attachmentIndex < MAX_COLOR_ATTACHMENTS)
    {
        const GLuint texture = m_colorAttachments[static_cast<size_t>(attachmentIndex)];
        if (texture == 0)
        {
            Logger::error("Framebuffer::bindColorTexture — attachment "
                + std::to_string(attachmentIndex) + " requested but "
                + kSlotFlagNames[attachmentIndex] + " is not enabled");
            return;
        }
        glBindTextureUnit(static_cast<GLuint>(textureUnit), texture);
        return;
    }
    glBindTextureUnit(static_cast<GLuint>(textureUnit), m_colorAttachments[0]);
}

void Framebuffer::clearSecondAttachment()
{
    clearColorAttachment(1);
}

void Framebuffer::clearThirdAttachment()
{
    clearColorAttachment(2);
}

void Framebuffer::clearFourthAttachment()
{
    clearColorAttachment(3);
}

void Framebuffer::clearColorAttachment(int slot)
{
    if (m_colorAttachments[static_cast<size_t>(slot)] == 0)
    {
        return;
    }
    const GLfloat zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glClearNamedFramebufferfv(m_fboId, GL_COLOR, slot, zero);
}

void Framebuffer::setDrawFirstAttachmentOnly(bool firstOnly)
{
    if (m_colorAttachments[1] == 0)
    {
        return;
    }
    GLsizei count = 2;
    for (int slot = 2; slot < MAX_COLOR_ATTACHMENTS; ++slot)
    {
        if (m_colorAttachments[static_cast<size_t>(slot)] != 0)
        {
            count = slot + 1;
        }
    }
    glNamedFramebufferDrawBuffers(m_fboId, firstOnly ? 1 : count, kDrawBuffers);
}

void Framebuffer::bindDepthTexture(int textureUnit)
{
    if (textureUnit < 0 || textureUnit > 31)
    {
        Logger::error("Framebuffer::bindDepthTexture — invalid texture unit: "
            + std::to_string(textureUnit));
        return;
    }
    if (m_isDepthRenderbuffer)
    {
        Logger::warning("Cannot bind depth renderbuffer as texture — use isDepthTexture=true");
        return;
    }
    glBindTextureUnit(static_cast<GLuint>(textureUnit), m_depthAttachment);
}

GLuint Framebuffer::getId() const
{
    return m_fboId;
}

GLuint Framebuffer::getColorAttachmentId() const
{
    return m_colorAttachments[0];
}

GLuint Framebuffer::getColorAttachmentId(int attachmentIndex) const
{
    if (attachmentIndex >= 1 && attachmentIndex < MAX_COLOR_ATTACHMENTS)
    {
        return m_colorAttachments[static_cast<size_t>(attachmentIndex)];
    }
    return m_colorAttachments[0];
}

bool Framebuffer::wantsColorAttachment(int slot) const
{
    switch (slot)
    {
        case 1:  return m_config.secondColorAttachment;
        case 2:  return m_config.thirdColorAttachment;
        case 3:  return m_config.fourthColorAttachment;
        default: return false;
    }
}

GLuint Framebuffer::getDepthTextureId() const
{
    return m_isDepthRenderbuffer ? 0 : m_depthAttachment;
}

int Framebuffer::getWidth() const
{
    return m_config.width;
}

int Framebuffer::getHeight() const
{
    return m_config.height;
}

bool Framebuffer::isMultisampled() const
{
    return m_config.samples > 1;
}

const FramebufferConfig& Framebuffer::getConfig() const
{
    return m_config;
}

void Framebuffer::create()
{
    // Create FBO with DSA
    glCreateFramebuffers(1, &m_fboId);

    bool isMultisample = m_config.samples > 1;
    GLenum colorFormat = m_config.isFloatingPoint ? GL_RGBA16F : GL_RGBA8;

    // --- Color attachment ---
    if (m_config.hasColorAttachment)
    {
        GLuint& color0 = m_colorAttachments[0];
        if (isMultisample)
        {
            glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &color0);
            glTextureStorage2DMultisample(color0, m_config.samples,
                                          colorFormat, m_config.width, m_config.height, GL_TRUE);
            glNamedFramebufferTexture(m_fboId, GL_COLOR_ATTACHMENT0, color0, 0);
        }
        else
        {
            glCreateTextures(GL_TEXTURE_2D, 1, &color0);
            glTextureStorage2D(color0, 1, colorFormat, m_config.width, m_config.height);

            glTextureParameteri(color0, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(color0, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(color0, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(color0, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(m_fboId, GL_COLOR_ATTACHMENT0, color0, 0);
        }

        // --- Optional MRT attachments (e.g. motion vectors at 1, world normals at 2) ---
        // Built generically as bundle-wide infrastructure; each reuses attachment 0's
        // format (RGBA16F on the TAA scene FBO: att1 .rg=motion/.b=coverage; att2 .rgb=normal).
        // Only the non-MSAA path is supported — these live on the non-MSAA TAA scene FBO and
        // need no multisample resolve. The draw-buffer list must be contiguous from
        // attachment 0, so each extra attachment requires the previous one.
        bool wantsMrt = false;
        for (int slot = 1; slot < MAX_COLOR_ATTACHMENTS; ++slot)
        {
            wantsMrt = wantsMrt || wantsColorAttachment(slot);
        }
        if (wantsMrt && !isMultisample)
        {
            // Contiguous draw-buffer list; count follows the highest enabled attachment.
            GLsizei attachmentCount = 2;
            for (int slot = 1; slot < MAX_COLOR_ATTACHMENTS; ++slot)
            {
                if (!wantsColorAttachment(slot))
                {
                    continue;
                }
                GLuint& tex = m_colorAttachments[static_cast<size_t>(slot)];
                glCreateTextures(GL_TEXTURE_2D, 1, &tex);
                glTextureStorage2D(tex, 1, colorFormat, m_config.width, m_config.height);
                glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glNamedFramebufferTexture(m_fboId, kDrawBuffers[slot], tex, 0);
                attachmentCount = std::max(attachmentCount, static_cast<GLsizei>(slot + 1));
            }
            glNamedFramebufferDrawBuffers(m_fboId, attachmentCount, kDrawBuffers);
        }
        else if (wantsMrt)
        {
            Logger::error("Framebuffer: MRT attachment requested on a multisampled FBO — "
                "not supported (motion/normal MRT must be non-MSAA)");
        }
    }
    else
    {
        // Depth-only FBO (e.g., shadow map) — no color output
        glNamedFramebufferDrawBuffer(m_fboId, GL_NONE);
        glNamedFramebufferReadBuffer(m_fboId, GL_NONE);
    }

    // --- Depth attachment ---
    if (m_config.hasDepthAttachment)
    {
        bool useDepthTexture = m_config.isDepthTexture && !isMultisample;

        if (useDepthTexture)
        {
            // Sampleable depth texture (for shadow maps, SSAO)
            glCreateTextures(GL_TEXTURE_2D, 1, &m_depthAttachment);
            glTextureStorage2D(m_depthAttachment, 1, kDepthFormat,
                               m_config.width, m_config.height);
            glTextureParameteri(m_depthAttachment, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(m_depthAttachment, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(m_depthAttachment, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glTextureParameteri(m_depthAttachment, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
            glTextureParameterfv(m_depthAttachment, GL_TEXTURE_BORDER_COLOR, borderColor);
            glNamedFramebufferTexture(m_fboId, GL_DEPTH_ATTACHMENT, m_depthAttachment, 0);
            m_isDepthRenderbuffer = false;
        }
        else if (isMultisample)
        {
            // Multisampled depth renderbuffer
            glCreateRenderbuffers(1, &m_depthAttachment);
            glNamedRenderbufferStorageMultisample(m_depthAttachment, m_config.samples,
                                                  kDepthFormat,
                                                  m_config.width, m_config.height);
            glNamedFramebufferRenderbuffer(m_fboId, GL_DEPTH_ATTACHMENT,
                                           GL_RENDERBUFFER, m_depthAttachment);
            m_isDepthRenderbuffer = true;
        }
        else
        {
            // Regular depth renderbuffer
            glCreateRenderbuffers(1, &m_depthAttachment);
            glNamedRenderbufferStorage(m_depthAttachment, kDepthFormat,
                                       m_config.width, m_config.height);
            glNamedFramebufferRenderbuffer(m_fboId, GL_DEPTH_ATTACHMENT,
                                           GL_RENDERBUFFER, m_depthAttachment);
            m_isDepthRenderbuffer = true;
        }
    }

    // Check for OpenGL errors during FBO setup
#ifndef NDEBUG
    GLenum glErr;
    while ((glErr = glGetError()) != GL_NO_ERROR)
    {
        Logger::error("OpenGL error during FBO creation: 0x"
            + std::to_string(static_cast<unsigned int>(glErr)));
    }
#endif

    // Verify completeness (DSA)
    GLenum status = glCheckNamedFramebufferStatus(m_fboId, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        Logger::error("Framebuffer incomplete — status: "
            + framebufferStatusText(status));
        m_isComplete = false;
    }
    else
    {
        m_isComplete = true;
        Logger::debug("Framebuffer created: "
            + std::to_string(m_config.width) + "x" + std::to_string(m_config.height)
            + (isMultisample ? " (" + std::to_string(m_config.samples) + "x MSAA)" : "")
            + (m_config.isFloatingPoint ? " HDR" : ""));
    }
}

void Framebuffer::cleanup()
{
    // Every slot, so resize() (cleanup() + create()) never orphans a texture.
    for (GLuint& texture : m_colorAttachments)
    {
        if (texture != 0)
        {
            glDeleteTextures(1, &texture);
            texture = 0;
        }
    }

    if (m_depthAttachment != 0)
    {
        if (m_isDepthRenderbuffer)
        {
            glDeleteRenderbuffers(1, &m_depthAttachment);
        }
        else
        {
            glDeleteTextures(1, &m_depthAttachment);
        }
        m_depthAttachment = 0;
    }

    if (m_fboId != 0)
    {
        glDeleteFramebuffers(1, &m_fboId);
        m_fboId = 0;
    }
}

bool Framebuffer::isComplete() const
{
    return m_isComplete;
}

std::string framebufferStatusText(GLenum status)
{
    char text[16];
    std::snprintf(text, sizeof(text), "0x%X", static_cast<unsigned int>(status));
    return text;
}

} // namespace Vestige
