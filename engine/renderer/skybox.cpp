// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skybox.cpp
/// @brief Skybox implementation.
#include "renderer/skybox.h"
#include "renderer/equirect_to_cubemap.h"
#include "renderer/texture.h"
#include "profiler/run_inputs.h"
#include "utils/load_guard.h"
#include "utils/stb_pixels.h"
#include "core/logger.h"

#include <glm/glm.hpp>

#include <stb_image.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <vector>

namespace Vestige
{

// Skybox cube vertices (36 vertices, inward-facing)
static const float SKYBOX_VERTICES[] = {
    // Back face
    -1.0f,  1.0f, -1.0f,
    -1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f, -1.0f,

    // Front face
    -1.0f, -1.0f,  1.0f,
    -1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,
    -1.0f, -1.0f,  1.0f,

    // Left face
    -1.0f,  1.0f,  1.0f,
    -1.0f,  1.0f, -1.0f,
    -1.0f, -1.0f, -1.0f,
    -1.0f, -1.0f, -1.0f,
    -1.0f, -1.0f,  1.0f,
    -1.0f,  1.0f,  1.0f,

    // Right face
     1.0f,  1.0f, -1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,

    // Top face
    -1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f,  1.0f,

    // Bottom face
    -1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f, -1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,
    -1.0f, -1.0f,  1.0f,
    -1.0f, -1.0f, -1.0f,
};

Skybox::Skybox()
{
    createCubeVAO();
}

Skybox::~Skybox()
{
    if (m_vao != 0)
    {
        glDeleteVertexArrays(1, &m_vao);
    }
    if (m_vbo != 0)
    {
        glDeleteBuffers(1, &m_vbo);
    }
    if (m_cubemapTexture != 0)
    {
        glDeleteTextures(1, &m_cubemapTexture);
    }
}

void Skybox::createCubeVAO()
{
    // Create buffer with DSA (immutable storage for static geometry)
    glCreateBuffers(1, &m_vbo);
    glNamedBufferStorage(m_vbo, sizeof(SKYBOX_VERTICES), SKYBOX_VERTICES, 0);

    // Create VAO with DSA
    glCreateVertexArrays(1, &m_vao);
    glVertexArrayVertexBuffer(m_vao, 0, m_vbo, 0, 3 * sizeof(float));

    // Position attribute (location 0)
    glEnableVertexArrayAttrib(m_vao, 0);
    glVertexArrayAttribFormat(m_vao, 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(m_vao, 0, 0);

    Logger::debug("Skybox cube VAO created");
}

namespace
{
/// Deletes a cube map that is not finished, however its building ends.
class UnfinishedCubemap
{
public:
    UnfinishedCubemap() { glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &m_id); }
    ~UnfinishedCubemap() { glDeleteTextures(1, &m_id); }  // GL ignores 0
    UnfinishedCubemap(const UnfinishedCubemap&) = delete;
    UnfinishedCubemap& operator=(const UnfinishedCubemap&) = delete;

    GLuint id() const { return m_id; }

    /// Hands the texture over.
    GLuint release()
    {
        const GLuint id = m_id;
        m_id = 0;
        return id;
    }

private:
    GLuint m_id = 0;
};

/// Decodes one face as RGBA. Null when it cannot be read; a file whose reading
/// throws is refused by its own name.
StbPixels<unsigned char> readFace(const std::string& path, int& width, int& height)
{
    return loadOrRefuse("Texture", path, [&]
    {
        noteRunInput(path);
        int channels = 0;
        return StbPixels<unsigned char>(stbi_load(path.c_str(), &width, &height, &channels, 4));
    });
}
} // namespace

bool Skybox::loadCubemap(const std::vector<std::string>& faces)
{
    if (faces.size() != 6)
    {
        Logger::error("Cubemap requires exactly 6 face images");
        return false;
    }
    return loadOrRefuse("Texture", "the six pictures of a sky", [&] { return readCubemap(faces); });
}

bool Skybox::readCubemap(const std::vector<std::string>& faces)
{
    stbi_set_flip_vertically_on_load_thread(0);  // Cubemaps are not flipped

    // Read every header before decoding anything: a small file can name any
    // size, and a cube map's faces must be square, equal and within GL's limit.
    int firstW = 0;
    int firstH = 0;
    {
        GLint maxCubeSize = 0;
        glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maxCubeSize);
        for (size_t i = 0; i < faces.size(); ++i)
        {
            int headerW = 0;
            int headerH = 0;
            int headerCh = 0;
            if (!stbi_info(faces[i].c_str(), &headerW, &headerH, &headerCh))
            {
                Logger::error("Failed to load cubemap face: " + faces[i]);
                return false;
            }
            if (i == 0)
            {
                if (!cubemapFaceSizeAcceptable(headerW, headerH) || headerW > maxCubeSize)
                {
                    Logger::error("Cubemap face size " + std::to_string(headerW) + "x"
                        + std::to_string(headerH) + " is not square or is too large: "
                        + faces[i]);
                    return false;
                }
                firstW = headerW;
                firstH = headerH;
            }
            else if (headerW != firstW || headerH != firstH)
            {
                Logger::error("Cubemap face size differs from the first face: " + faces[i]);
                return false;
            }
        }
    }

    // Load first face to determine dimensions for immutable storage allocation
    int width = 0;
    int height = 0;
    StbPixels<unsigned char> firstData = readFace(faces[0], width, height);
    if (!firstData)
    {
        Logger::error("Failed to load cubemap face: " + faces[0]);
        return false;
    }

    // The file can change between the header read and the decode, so the
    // decoded size must still be the one the header checks passed.
    if (width != firstW || height != firstH)
    {
        Logger::error("Cubemap face decoded to a size other than its header: " + faces[0]);
        return false;
    }

    // Every face is decoded as 4 channels (readFace()), so a grey or grey+alpha
    // face expands to RGBA and the upload never reads past the buffer.
    const GLenum format = GL_RGBA;
    const GLenum internalFormat = GL_RGBA8;

    // Build the new cubemap beside the current one: a reload that fails part
    // way keeps the sky already loaded (3D_E-0874).
    UnfinishedCubemap unfinished;
    const GLuint cubemap = unfinished.id();
    glTextureStorage2D(cubemap, 1, internalFormat, width, height);

    // Upload first face (face 0 = +X)
    glTextureSubImage3D(cubemap, 0, 0, 0, 0, width, height, 1,
                        format, GL_UNSIGNED_BYTE, firstData.get());
    firstData.reset();

    // Load and upload remaining 5 faces
    for (unsigned int i = 1; i < 6; i++)
    {
        int faceW = 0;
        int faceH = 0;
        const StbPixels<unsigned char> data = readFace(faces[i], faceW, faceH);

        if (data && (faceW != width || faceH != height))
        {
            Logger::error("Cubemap face size differs from the first face: " + faces[i]);
            return false;
        }

        if (data)
        {
            glTextureSubImage3D(cubemap, 0, 0, 0, static_cast<GLint>(i),
                                faceW, faceH, 1, GL_RGBA, GL_UNSIGNED_BYTE, data.get());
        }
        else
        {
            Logger::error("Failed to load cubemap face: " + faces[i]);
            return false;
        }
    }

    glTextureParameteri(cubemap, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(cubemap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(cubemap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(cubemap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(cubemap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    if (m_cubemapTexture != 0)
    {
        glDeleteTextures(1, &m_cubemapTexture);
    }
    m_cubemapTexture = unfinished.release();
    m_hasTexture = true;
    Logger::info("Cubemap loaded successfully");
    return true;
}

namespace
{
// Converted faces never exceed 1024, so a larger equirect source buys nothing;
// the area cap bounds the decoded buffer. Loaded cubemap faces share both caps.
constexpr int MAX_SOURCE_SIDE = 16384;
constexpr long long MAX_SOURCE_PIXELS = 8192LL * 4096LL;
} // namespace

bool Skybox::cubemapFaceSizeAcceptable(int width, int height)
{
    return width == height && width >= 1 && width <= MAX_SOURCE_SIDE
        && static_cast<long long>(width) * static_cast<long long>(height) <= MAX_SOURCE_PIXELS;
}

bool Skybox::equirectSizeAcceptable(int width, int height)
{
    return width >= 1 && height >= 2 && width <= MAX_SOURCE_SIDE && height <= MAX_SOURCE_SIDE
        && static_cast<long long>(width) * static_cast<long long>(height) <= MAX_SOURCE_PIXELS;
}

namespace
{

/// Creates the cubemap both paths fill. RGBA16F, not RGB16F: a compute
/// shader can write RGBA16F, and RGB16F is no image format.
GLuint createSkyCubemap(int faceSize)
{
    GLuint cubemap = 0;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &cubemap);
    glTextureStorage2D(cubemap, 1, GL_RGBA16F, faceSize, faceSize);
    return cubemap;
}

/// Converts on the CPU. Used when no GPU converter is ready, and the
/// reference equirect_to_cubemap.comp.glsl is tested against (3D_E-1190).
GLuint buildCubemapOnCpu(const float* hdrData, const unsigned char* ldrData,
                         int width, int height, int faceSize)
{
    // Taken before the cubemap is made: running out of memory here throws.
    std::vector<float> faceData(static_cast<size_t>(faceSize * faceSize * 3));
    const GLuint newCubemap = createSkyCubemap(faceSize);

    // Convert each cubemap face
    constexpr float PI = 3.14159265358979323846f;

    for (int face = 0; face < 6; face++)
    {
        for (int y = 0; y < faceSize; y++)
        {
            for (int x = 0; x < faceSize; x++)
            {
                // Convert pixel to normalized [-1, 1] face coordinates
                float u = (2.0f * (static_cast<float>(x) + 0.5f)
                           / static_cast<float>(faceSize)) - 1.0f;
                float v = (2.0f * (static_cast<float>(y) + 0.5f)
                           / static_cast<float>(faceSize)) - 1.0f;

                // Map to 3D direction based on cubemap face.
                // OpenGL cubemap convention (sc/tc from spec table 8.19):
                //   +X: sc=-z, tc=-y    -X: sc=+z, tc=-y
                //   +Y: sc=+x, tc=+z    -Y: sc=+x, tc=-z
                //   +Z: sc=+x, tc=-y    -Z: sc=-x, tc=-y
                // u maps to sc direction, -v maps to tc (v increases bottom→top
                // in GL texture, but tc=-y means positive y is at the bottom).
                glm::vec3 dir;
                switch (face)
                {
                    case 0: dir = glm::vec3( 1.0f,   -v,   -u); break; // +X
                    case 1: dir = glm::vec3(-1.0f,   -v,    u); break; // -X
                    case 2: dir = glm::vec3(    u, 1.0f,    v); break; // +Y
                    case 3: dir = glm::vec3(    u, -1.0f,  -v); break; // -Y
                    case 4: dir = glm::vec3(    u,   -v, 1.0f); break; // +Z
                    case 5: dir = glm::vec3(   -u,   -v, -1.0f); break; // -Z
                }
                dir = glm::normalize(dir);

                // Convert direction to equirectangular UV
                float phi = std::atan2(dir.z, dir.x);      // [-PI, PI]
                float theta = std::asin(glm::clamp(dir.y, -1.0f, 1.0f)); // [-PI/2, PI/2]

                float eu = phi / (2.0f * PI) + 0.5f;       // [0, 1]
                // Invert: up (theta=+PI/2) → ev=0 (top of image = sky)
                //         down (theta=-PI/2) → ev=1 (bottom = ground)
                float ev = 0.5f - theta / PI;               // [0, 1]

                // Bilinear sample from equirect source
                float sx = eu * static_cast<float>(width) - 0.5f;
                float sy = ev * static_cast<float>(height) - 0.5f;

                int ix = static_cast<int>(std::floor(sx));
                int iy = static_cast<int>(std::floor(sy));
                float fx = sx - static_cast<float>(ix);
                float fy = sy - static_cast<float>(iy);

                // Horizontal wrap, vertical clamp. The lower row comes from
                // the unclamped one: above the top row's centre both rows
                // are row 0, as CLAMP_TO_EDGE samples (3D_E-1190).
                ix = ((ix % width) + width) % width;
                int ix1 = (ix + 1) % width;
                int iy1 = glm::clamp(iy + 1, 0, height - 1);
                iy = glm::clamp(iy, 0, height - 1);

                glm::vec3 color;
                if (hdrData)
                {
                    auto sample = [&](int px, int py) -> glm::vec3
                    {
                        int idx = (py * width + px) * 3;
                        return glm::vec3(hdrData[idx], hdrData[idx + 1], hdrData[idx + 2]);
                    };
                    glm::vec3 c00 = sample(ix, iy);
                    glm::vec3 c10 = sample(ix1, iy);
                    glm::vec3 c01 = sample(ix, iy1);
                    glm::vec3 c11 = sample(ix1, iy1);
                    color = glm::mix(glm::mix(c00, c10, fx), glm::mix(c01, c11, fx), fy);
                }
                else
                {
                    auto sample = [&](int px, int py) -> glm::vec3
                    {
                        int idx = (py * width + px) * 3;
                        return glm::vec3(ldrData[idx], ldrData[idx + 1], ldrData[idx + 2])
                               / 255.0f;
                    };
                    glm::vec3 c00 = sample(ix, iy);
                    glm::vec3 c10 = sample(ix1, iy);
                    glm::vec3 c01 = sample(ix, iy1);
                    glm::vec3 c11 = sample(ix1, iy1);
                    color = glm::mix(glm::mix(c00, c10, fx), glm::mix(c01, c11, fx), fy);
                }

                // Keep the sun's full radiance for the visible sky (3D_E-0772);
                // the IBL capture applies IBL_MAX_RADIANCE itself. The upper
                // bound is a half float's largest finite value, so no texel
                // becomes inf.
                constexpr float HALF_FLOAT_MAX = 65504.0f;
                color = glm::clamp(color, glm::vec3(0.0f), glm::vec3(HALF_FLOAT_MAX));

                size_t outIdx = static_cast<size_t>((y * faceSize + x) * 3);
                faceData[outIdx + 0] = color.r;
                faceData[outIdx + 1] = color.g;
                faceData[outIdx + 2] = color.b;
            }
        }

        glTextureSubImage3D(newCubemap, 0, 0, 0, face,
                            faceSize, faceSize, 1, GL_RGB, GL_FLOAT, faceData.data());
    }

    return newCubemap;
}

/// Converts on the GPU: uploads the image as a texture and runs
/// EquirectToCubemap on it. Returns 0 when GL reports an error, such as
/// running out of memory for a large sky, so the caller can use the CPU.
GLuint buildCubemapOnGpu(const float* hdrData, const unsigned char* ldrData,
                         int width, int height, int faceSize,
                         const EquirectToCubemap& converter)
{
    // Errors raised before this call are not this conversion's; report them.
    for (GLenum error = glGetError(); error != GL_NO_ERROR; error = glGetError())
    {
        Logger::warning("Skybox: GL error " + std::to_string(error)
            + " pending before the GPU sky conversion");
    }

    GLuint source = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &source);
    glTextureStorage2D(source, 1, hdrData ? GL_RGB32F : GL_RGB8, width, height);

    // An RGB8 row of an odd width is not a multiple of 4 bytes.
    GLint previousAlignment = 4;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previousAlignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (hdrData)
    {
        glTextureSubImage2D(source, 0, 0, 0, width, height, GL_RGB, GL_FLOAT, hdrData);
    }
    else
    {
        glTextureSubImage2D(source, 0, 0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, ldrData);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, previousAlignment);

    // Wrap across the left and right edges, clamp at the poles: the CPU
    // loop's sampling.
    glTextureParameteri(source, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(source, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(source, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(source, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    const GLuint newCubemap = createSkyCubemap(faceSize);
    converter.convert(source, newCubemap, faceSize);
    glDeleteTextures(1, &source);

    const GLenum error = glGetError();
    if (error != GL_NO_ERROR)
    {
        Logger::warning("Skybox: GPU sky conversion failed (GL error "
            + std::to_string(error) + "); converting on the CPU");
        while (glGetError() != GL_NO_ERROR)
        {
        }
        glDeleteTextures(1, &newCubemap);
        return 0;
    }
    return newCubemap;
}

/// Reads an EXR as RGB floats, top row first, as stbi_loadf gives an HDR.
/// Empty when it cannot be read; the log says why.
std::vector<float> loadExrTopDown(const std::string& path, int& width, int& height)
{
    return loadOrRefuse("Texture", path, [&]
    {
        std::vector<float> rgba;
        std::vector<float> rgb;
        if (!Texture::decodeExr(path, width, height, rgba))
        {
            return rgb;
        }
        const size_t columns = static_cast<size_t>(width);
        const size_t rows = static_cast<size_t>(height);
        rgb.resize(columns * rows * 3);
        for (size_t y = 0; y < rows; ++y)
        {
            // decodeExr() puts the bottom row first.
            const float* source = rgba.data() + (rows - 1 - y) * columns * 4;
            float* target = rgb.data() + y * columns * 3;
            for (size_t x = 0; x < columns; ++x)
            {
                std::copy_n(source + x * 4, 3, target + x * 3);
            }
        }
        return rgb;
    });
}

} // namespace

bool Skybox::loadEquirectangular(const std::string& path,
                                 const EquirectToCubemap* converter)
{
    return loadOrRefuse("Texture", path, [&] { return readEquirectangular(path, converter); });
}

bool Skybox::readEquirectangular(const std::string& path, const EquirectToCubemap* converter)
{
    // AUDIT M26: cap on-disk equirect size before handing off to stb_image.
    // A hostile 10 GB HDR header would otherwise drive stbi into multi-GB
    // allocations.
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const std::uintmax_t sz = fs::file_size(path, ec);
        constexpr std::uintmax_t MAX_EQUIRECT_BYTES =
            512ULL * 1024ULL * 1024ULL;
        if (!ec && sz > MAX_EQUIRECT_BYTES)
        {
            Logger::error("Skybox equirect exceeds "
                + std::to_string(MAX_EQUIRECT_BYTES) + "-byte cap: "
                + path + " (" + std::to_string(sz) + " bytes)");
            return false;
        }
    }

    // The file cap does not bound the decoded size: a small compressed file
    // can name any width and height. Read the header first and refuse what
    // Texture also refuses. One row would give a face size of zero.
    bool isExr = false;
    {
        int headerW = 0;
        int headerH = 0;
        if (!Texture::readFileSize(path, headerW, headerH, isExr))
        {
            Logger::error("Failed to load equirectangular map: " + path);
            return false;
        }
        if (!equirectSizeAcceptable(headerW, headerH))
        {
            Logger::error("Skybox equirect size " + std::to_string(headerW) + "x"
                + std::to_string(headerH) + " is outside the accepted range: " + path);
            return false;
        }
    }

    // Load equirectangular image (HDR float or LDR byte)
    // No vertical flip: row 0 = top of image = north pole (sky).
    // The sampling math maps directions to UV with this convention.
    stbi_set_flip_vertically_on_load_thread(0);

    int width = 0;
    int height = 0;
    int channels = 0;
    const bool isHdr = isExr || stbi_is_hdr(path.c_str());

    std::vector<float> exrPixels;
    StbPixels<float> stbHdrData;
    StbPixels<unsigned char> ldrPixels;

    if (isExr)
    {
        exrPixels = loadExrTopDown(path, width, height);
    }
    else if (isHdr)
    {
        noteRunInput(path);
        stbHdrData.reset(stbi_loadf(path.c_str(), &width, &height, &channels, 3));
    }
    else
    {
        noteRunInput(path);
        ldrPixels.reset(stbi_load(path.c_str(), &width, &height, &channels, 3));
    }
    const float* hdrData = exrPixels.empty() ? stbHdrData.get() : exrPixels.data();
    const unsigned char* ldrData = ldrPixels.get();

    if (!hdrData && !ldrData)
    {
        Logger::error("Failed to load equirectangular map: " + path);
        return false;
    }

    // The file can change between the header read and the decode, so the
    // decoded size is checked again before it is used.
    if (!equirectSizeAcceptable(width, height))
    {
        Logger::error("Skybox equirect decoded to an unusable size: " + path);
        return false;
    }

    // Face size: standard convention is height/2 for 2:1 equirect aspect
    // Cap at 1024 to keep memory/time reasonable
    int faceSize = std::min(height / 2, 1024);

    const bool onGpu = converter != nullptr && converter->isReady();
    Logger::info("Converting equirectangular " + std::to_string(width) + "x"
        + std::to_string(height) + (isHdr ? " HDR" : " LDR") + " to "
        + std::to_string(faceSize) + "x" + std::to_string(faceSize) + " cubemap"
        + (onGpu ? " on the GPU" : " on the CPU"));

    // Build the new cubemap on the side; the old one is deleted only once the
    // new one is complete.
    // On the GPU path the time covers the upload and queuing the work, not
    // the GPU's run of it.
    const auto convertStart = std::chrono::steady_clock::now();
    GLuint newCubemap = onGpu
        ? buildCubemapOnGpu(hdrData, ldrData, width, height, faceSize, *converter)
        : 0;
    if (newCubemap == 0)
    {
        newCubemap = buildCubemapOnCpu(hdrData, ldrData, width, height, faceSize);
    }
    const double convertMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - convertStart).count();

    glTextureParameteri(newCubemap, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(newCubemap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(newCubemap, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(newCubemap, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(newCubemap, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    if (m_cubemapTexture != 0)
    {
        glDeleteTextures(1, &m_cubemapTexture);
    }
    m_cubemapTexture = newCubemap;
    m_hasTexture = true;
    Logger::info("Equirectangular map loaded and converted to cubemap ("
        + std::to_string(faceSize) + "x" + std::to_string(faceSize) + ") in "
        + std::to_string(static_cast<int>(convertMs + 0.5)) + " ms");
    return true;
}

void Skybox::draw() const
{
    glBindVertexArray(m_vao);

    if (m_hasTexture)
    {
        glBindTextureUnit(0, m_cubemapTexture);
    }

    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);
}

bool Skybox::hasTexture() const
{
    return m_hasTexture;
}

GLuint Skybox::getTextureId() const
{
    return m_cubemapTexture;
}

} // namespace Vestige
