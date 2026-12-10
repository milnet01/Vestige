// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file equirect_to_cubemap.cpp
/// @brief EquirectToCubemap implementation.
#include "renderer/equirect_to_cubemap.h"

namespace Vestige
{

bool EquirectToCubemap::init(const std::string& computePath)
{
    m_ready = m_shader.loadComputeShader(computePath);
    return m_ready;
}

void EquirectToCubemap::convert(GLuint equirectTexture, GLuint cubemap, int faceSize) const
{
    constexpr int GROUP_SIZE = 8;  // local_size_x and _y in the shader
    const auto groups = static_cast<GLuint>((faceSize + GROUP_SIZE - 1) / GROUP_SIZE);

    GLint previousProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    GLint previousActiveUnit = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousActiveUnit);
    glActiveTexture(GL_TEXTURE0);
    GLint previousUnit0Texture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousUnit0Texture);
    glActiveTexture(static_cast<GLenum>(previousActiveUnit));

    m_shader.use();
    m_shader.setInt("u_faceSize", faceSize);
    glBindTextureUnit(0, equirectTexture);
    glBindImageTexture(0, cubemap, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(groups, groups, 6);

    // The cubemap is next sampled (sky, IBL capture) or read back.
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);

    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    // A program or texture deleted while bound stays alive only while bound;
    // once unbound above it is gone, and restoring it would be an error.
    const auto texture = static_cast<GLuint>(previousUnit0Texture);
    glBindTextureUnit(0, glIsTexture(texture) ? texture : 0);
    const auto program = static_cast<GLuint>(previousProgram);
    glUseProgram(glIsProgram(program) ? program : 0);
}

} // namespace Vestige
