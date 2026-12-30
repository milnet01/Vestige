// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file texture.cpp
/// @brief Texture implementation using stb_image and tinyexr.
#include "renderer/texture.h"
#include "profiler/run_inputs.h"
#include "core/logger.h"
#include "utils/load_guard.h"
#include "utils/stb_pixels.h"

#include <stb_image.h>
#include <tinyexr.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <new>
#include <system_error>
#include <vector>

namespace Vestige
{

/// @brief Computes number of mip levels for a 2D texture.
static GLsizei computeMipLevels(int width, int height)
{
    int maxDim = std::max(width, height);
    return static_cast<GLsizei>(std::floor(std::log2(maxDim))) + 1;
}

GLuint createRepeatingTexture(GLenum internalFormat, GLenum dataFormat, int size,
                              const unsigned char* pixels)
{
    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, computeMipLevels(size, size), internalFormat, size, size);

    // Rows that are not a multiple of 4 bytes would shear at the default
    // GL_UNPACK_ALIGNMENT of 4.
    int channels = 4;
    switch (dataFormat)
    {
        case GL_RED: channels = 1; break;
        case GL_RG:  channels = 2; break;
        case GL_RGB: channels = 3; break;
        default:     break;
    }
    const bool unalignedRows = (size * channels) % 4 != 0;
    if (unalignedRows)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }
    glTextureSubImage2D(texture, 0, 0, 0, size, size, dataFormat, GL_UNSIGNED_BYTE, pixels);
    if (unalignedRows)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    }

    glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateTextureMipmap(texture);
    return texture;
}

/// @brief A content id no upload in this process has had (see getContentId).
static uint64_t nextContentId()
{
    static std::atomic<uint64_t> s_next{1};
    return s_next.fetch_add(1, std::memory_order_relaxed);
}

/// Largest width or height any load path accepts.
static constexpr int kMaxTextureSize = 16384;

static bool validTextureSize(int width, int height)
{
    return width > 0 && height > 0 && width <= kMaxTextureSize && height <= kMaxTextureSize;
}

/// The upload format for 8-bit data with this many channels (1, 3 or 4).
static GLenum dataFormatForChannels(int channels)
{
    if (channels == 4)
    {
        return GL_RGBA;
    }
    return channels == 1 ? GL_RED : GL_RGB;
}

/// @brief Checks if a file path ends with the given extension (case-insensitive).
static bool hasExtension(const std::string& path, const std::string& ext)
{
    if (path.size() < ext.size())
    {
        return false;
    }
    std::string ending = path.substr(path.size() - ext.size());
    std::transform(ending.begin(), ending.end(), ending.begin(), ::tolower);
    return ending == ext;
}

Texture::Texture()
    : m_textureId(0)
    , m_width(0)
    , m_height(0)
{
}

Texture::~Texture()
{
    if (m_textureId != 0)
    {
        glDeleteTextures(1, &m_textureId);
    }
}

Texture::Texture(Texture&& other) noexcept
    : m_textureId(other.m_textureId)
    , m_contentId(other.m_contentId)
    , m_width(other.m_width)
    , m_height(other.m_height)
    , m_filterMode(other.m_filterMode)
{
    other.m_textureId = 0;
    other.m_contentId = 0;
    other.m_width = 0;
    other.m_height = 0;
}

Texture& Texture::operator=(Texture&& other) noexcept
{
    if (this != &other)
    {
        if (m_textureId != 0)
        {
            glDeleteTextures(1, &m_textureId);
        }
        m_textureId = other.m_textureId;
        m_contentId = other.m_contentId;
        m_width = other.m_width;
        m_height = other.m_height;
        m_filterMode = other.m_filterMode;
        other.m_textureId = 0;
        other.m_contentId = 0;
        other.m_width = 0;
        other.m_height = 0;
    }
    return *this;
}

GLenum Texture::selectInternalFormat(int channels, bool linear)
{
    if (channels == 4)
    {
        return linear ? GL_RGBA8 : GL_SRGB8_ALPHA8;
    }
    else if (channels == 3)
    {
        return linear ? GL_RGB8 : GL_SRGB8;
    }
    else
    {
        // Always linear: GL has no sRGB format of one channel. An image file
        // meant as colour never gets here with one: see decodeForUpload.
        return GL_R8;
    }
}

void Texture::releaseGpuTexture()
{
    if (m_textureId != 0)
    {
        glDeleteTextures(1, &m_textureId);
        m_textureId = 0;
    }
    m_contentId = 0;
    m_width = 0;
    m_height = 0;
}

bool Texture::createAndUpload(GLenum internalFormat, GLenum dataFormat, GLenum dataType,
                              const void* pixels, std::size_t rowBytes)
{
    // Report and clear an older error, so the storage check below sees only
    // this texture's.
    for (GLenum err = glGetError(); err != GL_NO_ERROR; err = glGetError())
    {
        Logger::warning("Texture: GL error " + std::to_string(err)
                        + " was pending before a texture upload");
    }

    // Create texture with DSA (immutable storage)
    glCreateTextures(GL_TEXTURE_2D, 1, &m_textureId);
    m_contentId = nextContentId();

    glTextureParameteri(m_textureId, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(m_textureId, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTextureStorage2D(m_textureId, computeMipLevels(m_width, m_height), internalFormat,
                       m_width, m_height);

    // Without storage (GL_OUT_OF_MEMORY, for one) the texture samples black:
    // report the load as failed so the caller falls back.
    const GLenum storageError = glGetError();
    if (storageError != GL_NO_ERROR)
    {
        Logger::error(storageError == GL_OUT_OF_MEMORY
            ? std::string("Texture storage failed: out of GPU memory")
            : "Texture storage failed: GL error " + std::to_string(storageError));
        releaseGpuTexture();
        return false;
    }

    // Rows that are not a multiple of 4 bytes (3- or 1-channel data at most
    // widths) are misread at the default GL_UNPACK_ALIGNMENT of 4, which
    // shears the image into diagonal bands — the terrain "corduroy" artefact
    // fixed in 82d0738.
    const bool unalignedRows = rowBytes % 4 != 0;
    if (unalignedRows)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }
    glTextureSubImage2D(m_textureId, 0, 0, 0, m_width, m_height, dataFormat, dataType, pixels);
    if (unalignedRows)
    {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    }
    glGenerateTextureMipmap(m_textureId);

    // A new texture starts trilinear; put back the mode chosen for this one.
    applyFilterMode();
    return true;
}

/// Decodes through @p decode (stb: the channel count wanted, 0 for the
/// image's own), which writes the image's channel count to @p channels.
/// Grey + alpha has no upload format, so it is decoded again as RGBA: GL_RGB
/// would read w*h*3 bytes from a w*h*2 buffer and drop the alpha. A grey
/// colour image is decoded again as RGB: GL has no sRGB format of one channel.
template <typename Decode>
static unsigned char* decodeForUpload(Decode decode, int& channels, bool linear)
{
    unsigned char* data = decode(0);
    const int wanted = channels == 2 ? 4 : (channels == 1 && !linear ? 3 : 0);
    if (data && wanted != 0)
    {
        stbi_image_free(data);
        data = decode(wanted);
        channels = wanted;
    }
    return data;
}

bool Texture::uploadDecoded(unsigned char* data, int channels, bool linear,
                            const std::string& source)
{
    if (!validTextureSize(m_width, m_height))
    {
        Logger::error("Texture dimensions invalid or too large: " + source);
        stbi_image_free(data);
        m_width = 0;
        m_height = 0;
        return false;
    }

    const bool uploaded = createAndUpload(
        selectInternalFormat(channels, linear), dataFormatForChannels(channels),
        GL_UNSIGNED_BYTE, data,
        static_cast<std::size_t>(m_width) * static_cast<std::size_t>(channels));

    stbi_image_free(data);
    if (!uploaded)
    {
        return false;
    }
    if (channels == 1)
    {
        // A grey image is grey in every channel a shader reads, not only in red.
        static constexpr GLint GREY[] = {GL_RED, GL_RED, GL_RED, GL_ONE};
        glTextureParameteriv(m_textureId, GL_TEXTURE_SWIZZLE_RGBA, GREY);
    }

    Logger::debug("Texture loaded: " + source + " ("
        + std::to_string(m_width) + "x" + std::to_string(m_height)
        + ", " + std::to_string(channels) + " channels"
        + (linear ? ", linear" : ", sRGB") + ")");

    return true;
}

bool Texture::loadFromFile(const std::string& filePath, bool linear)
{
    return loadOrRefuse("Texture", filePath, [&] { return readFile(filePath, linear); });
}

bool Texture::readFile(const std::string& filePath, bool linear)
{
    releaseGpuTexture();

    // EXR files use tinyexr (float HDR data — always linear)
    if (hasExtension(filePath, ".exr"))
    {
        return loadFromExr(filePath);
    }

    // All other formats use stb_image (unsigned byte data)
    stbi_set_flip_vertically_on_load_thread(true);

    int channels = 0;
    noteRunInput(filePath);
    unsigned char* data = decodeForUpload(
        [&](int wanted)
        { return stbi_load(filePath.c_str(), &m_width, &m_height, &channels, wanted); },
        channels, linear);
    if (!data)
    {
        Logger::error("Failed to load texture: " + filePath + " — " + stbi_failure_reason());
        return false;
    }
    return uploadDecoded(data, channels, linear, filePath);
}

bool Texture::loadFromMemory(const unsigned char* compressedData, size_t dataSize,
                              bool linear)
{
    return loadOrRefuse("Texture", "a picture in memory",
                        [&] { return readMemory(compressedData, dataSize, linear); });
}

bool Texture::readMemory(const unsigned char* compressedData, size_t dataSize, bool linear)
{
    releaseGpuTexture();

    if (!compressedData || dataSize == 0)
    {
        Logger::error("Texture::loadFromMemory: null or empty compressed data");
        return false;
    }

    stbi_set_flip_vertically_on_load_thread(true);

    // Guard against size_t -> int truncation (stbi uses int for size)
    if (dataSize > static_cast<size_t>(std::numeric_limits<int>::max()))
    {
        Logger::error("Texture::loadFromMemory: data size exceeds INT_MAX");
        return false;
    }

    int channels = 0;
    unsigned char* data = decodeForUpload(
        [&](int wanted)
        {
            return stbi_load_from_memory(compressedData, static_cast<int>(dataSize),
                                         &m_width, &m_height, &channels, wanted);
        },
        channels, linear);
    if (!data)
    {
        Logger::error("Failed to decode texture from memory — " + std::string(stbi_failure_reason()));
        return false;
    }
    return uploadDecoded(data, channels, linear, "compressed data in memory");
}

bool Texture::loadFromMemory(const unsigned char* rawData, int width, int height,
                              int channels, bool linear)
{
    releaseGpuTexture();

    if (!rawData || !validTextureSize(width, height))
    {
        Logger::error("Texture::loadFromMemory: invalid raw data or dimensions");
        return false;
    }

    if (channels != 1 && channels != 3 && channels != 4)
    {
        Logger::error("Texture::loadFromMemory: unsupported channel count " + std::to_string(channels));
        return false;
    }

    m_width = width;
    m_height = height;

    // Flip vertically to match OpenGL convention (bottom-to-top)
    int rowBytes = width * channels;
    std::vector<unsigned char> flipped(static_cast<size_t>(rowBytes) * static_cast<size_t>(height));
    for (int y = 0; y < height; y++)
    {
        const unsigned char* srcRow = rawData + static_cast<size_t>(y) * static_cast<size_t>(rowBytes);
        unsigned char* dstRow = flipped.data()
            + static_cast<size_t>(height - 1 - y) * static_cast<size_t>(rowBytes);
        std::memcpy(dstRow, srcRow, static_cast<size_t>(rowBytes));
    }

    if (!createAndUpload(selectInternalFormat(channels, linear), dataFormatForChannels(channels),
                         GL_UNSIGNED_BYTE, flipped.data(), static_cast<std::size_t>(rowBytes)))
    {
        return false;
    }

    Logger::debug("Texture loaded from raw data ("
        + std::to_string(m_width) + "x" + std::to_string(m_height)
        + ", " + std::to_string(channels) + " channels"
        + (linear ? ", linear" : ", sRGB") + ")");

    return true;
}

/// The most numbers an EXR image may be decoded to: those of an RGBA image of
/// the largest size. One with more channels must be smaller.
static constexpr long long MOST_EXR_NUMBERS = 4LL * kMaxTextureSize * kMaxTextureSize;

/// How many tiles an EXR file has, over all the smaller copies of the image it
/// may hold; 0 when it names a kind of copies that does not exist. Counted the
/// way tinyexr does.
static long long countExrTiles(long long w, long long h, const EXRHeader& header)
{
    const bool roundUp = header.tile_rounding_mode == TINYEXR_TILE_ROUND_UP;
    // Each copy is half the size of the one before it, down to one pixel.
    const auto countLevels = [roundUp](long long size)
    {
        int last = 0;
        while (roundUp ? (1LL << last) < size : (2LL << last) <= size)
        {
            ++last;
        }
        return last + 1;
    };
    const auto tilesAlong = [roundUp](long long size, int level, long long tile)
    {
        const long long rounding = roundUp ? (1LL << level) - 1 : 0;
        const long long levelSize = std::max((size + rounding) >> level, 1LL);
        return (levelSize + tile - 1) / tile;
    };
    const long long tileW = header.tile_size_x;
    const long long tileH = header.tile_size_y;
    long long tiles = 0;
    switch (header.tile_level_mode)
    {
    case TINYEXR_TILE_ONE_LEVEL:
        return tilesAlong(w, 0, tileW) * tilesAlong(h, 0, tileH);
    case TINYEXR_TILE_MIPMAP_LEVELS:
        for (int level = 0; level < countLevels(std::max(w, h)); ++level)
        {
            tiles += tilesAlong(w, level, tileW) * tilesAlong(h, level, tileH);
        }
        return tiles;
    case TINYEXR_TILE_RIPMAP_LEVELS:
        // A copy for every width with every height.
        for (int levelY = 0; levelY < countLevels(h); ++levelY)
        {
            for (int levelX = 0; levelX < countLevels(w); ++levelX)
            {
                tiles += tilesAlong(w, levelX, tileW) * tilesAlong(h, levelY, tileH);
            }
        }
        return tiles;
    default:
        return 0;
    }
}

/// Whether an EXR header asks only for what its image can need. If not, says in
/// the log why. tinyexr takes the memory a header names without a check, and
/// writes to address 0 when it gets none: a crash that no catch stops.
/// @param memory Receives the bytes that decoding the image takes.
static bool isExrHeaderSane(const EXRHeader& header, const std::string& filePath,
                            std::size_t& memory)
{
    const auto refuse = [&filePath](const char* why)
    {
        Logger::error(std::string(why) + ": " + filePath);
        return false;
    };
    const long long w = static_cast<long long>(header.data_window.max_x)
                      - header.data_window.min_x + 1;
    const long long h = static_cast<long long>(header.data_window.max_y)
                      - header.data_window.min_y + 1;
    if (w < 1 || h < 1 || w > kMaxTextureSize || h > kMaxTextureSize)
    {
        return refuse("EXR texture dimensions invalid or too large");
    }
    // tinyexr compares each channel's layer name with all the others.
    static constexpr int MOST_CHANNELS = 1024;
    const long long channels = header.num_channels;
    if (channels < 1 || channels > MOST_CHANNELS || channels > MOST_EXR_NUMBERS / (w * h))
    {
        return refuse("EXR image has too many channels for its size");
    }
    long long numbers = w * h * channels;
    long long chunks = header.chunk_count;
    if (header.tiled != 0)
    {
        // Every tile is decoded whole, however little of it the image covers.
        // Smaller copies add a third to an image.
        static constexpr long long MOST_TILE_NUMBERS = MOST_EXR_NUMBERS / 2 * 3;
        const long long tileW = header.tile_size_x;
        const long long tileH = header.tile_size_y;
        const bool sizeFits = tileW >= 1 && tileH >= 1 && tileW <= kMaxTextureSize
            && tileH <= kMaxTextureSize;
        const long long tiles = sizeFits ? countExrTiles(w, h, header) : 0;
        if (tiles < 1 || tiles > MOST_TILE_NUMBERS / (tileW * tileH * channels))
        {
            return refuse("EXR tiles invalid or too large");
        }
        numbers = tiles * tileW * tileH * channels;
        chunks = tiles;
    }
    // Each chunk has an entry of eight bytes in the file, and holds at least one
    // row unless it is a tile.
    std::error_code ec;
    const std::uintmax_t bytes = std::filesystem::file_size(filePath, ec);
    if (ec || (header.tiled == 0 && chunks > h)
        || (chunks > 0 && static_cast<std::uintmax_t>(chunks) > bytes / 8))
    {
        return refuse("EXR file lists more chunks than it can hold");
    }
    memory = static_cast<std::size_t>(numbers) * sizeof(float)
        + static_cast<std::size_t>(w * h) * 4 * sizeof(float)
        + static_cast<std::size_t>(std::max(chunks, 0LL)) * sizeof(EXRTile);
    return true;
}

/// Reads the size of an EXR image, and the memory that decoding it takes. False,
/// with the reason in the log, for a file that must not be given to LoadEXR.
static bool readExrSize(const std::string& filePath, int& width, int& height,
                        std::size_t& memory)
{
    // The header is read from the start of the file only. tinyexr takes many
    // times its size, and a real one, thumbnail and all, is far below this.
    static constexpr std::size_t MOST_HEADER_BYTES = std::size_t{16} * 1024 * 1024;
    std::vector<unsigned char> start;
    {
        std::error_code ec;
        const std::uintmax_t bytes = std::filesystem::file_size(filePath, ec);
        std::ifstream file(filePath, std::ios::binary);
        if (!ec && file)
        {
            start.resize(static_cast<std::size_t>(
                std::min<std::uintmax_t>(bytes, MOST_HEADER_BYTES)));
            file.read(reinterpret_cast<char*>(start.data()),
                      static_cast<std::streamsize>(start.size()));
            start.resize(static_cast<std::size_t>(file.gcount()));
        }
    }

    EXRVersion version;
    EXRHeader header;
    InitEXRHeader(&header);
    const char* headerErr = nullptr;
    // Multi-part and deep files are refused before any header parse, as
    // LoadEXR refuses them: tinyexr's multi-part header parser carries
    // an unfixed advisory (CVE-2026-110597, SECURITY.md).
    if (start.empty()
        || ParseEXRVersionFromMemory(&version, start.data(), start.size()) != TINYEXR_SUCCESS
        || version.multipart != 0 || version.non_image != 0
        || ParseEXRHeaderFromMemory(&header, &version, start.data(), start.size(), &headerErr)
               != TINYEXR_SUCCESS)
    {
        Logger::error("Failed to read EXR header: " + filePath
            + (headerErr ? std::string(" — ") + headerErr : std::string()));
        FreeEXRErrorMessage(headerErr);
        FreeEXRHeader(&header);
        return false;
    }
    const bool sane = isExrHeaderSane(header, filePath, memory);
    if (sane)
    {
        width = header.data_window.max_x - header.data_window.min_x + 1;
        height = header.data_window.max_y - header.data_window.min_y + 1;
    }
    FreeEXRHeader(&header);
    return sane;
}

/// Whether this much memory can be had now.
static bool isMemoryFree(std::size_t bytes)
{
    void* const probe = ::operator new(bytes, std::nothrow);
    const bool isFree = probe != nullptr;
    ::operator delete(probe);
    return isFree;
}

bool Texture::readFileSize(const std::string& filePath, int& width, int& height, bool& isFloat)
{
    isFloat = hasExtension(filePath, ".exr");
    if (isFloat)
    {
        return loadOrRefuse("Texture", filePath,
                            [&]
        {
            std::size_t memory = 0;
            return readExrSize(filePath, width, height, memory);
        });
    }
    int channels = 0;
    return stbi_info(filePath.c_str(), &width, &height, &channels) != 0;
}

/// Frees what tinyexr hands out.
struct ExrPixelsDeleter
{
    void operator()(float* pixels) const { free(pixels); }
};

/// Texture::decodeExr(), but it may throw.
static bool readExrPixels(const std::string& filePath, int& width, int& height,
                          std::vector<float>& rgba)
{
    noteRunInput(filePath);

    // LoadEXR allocates the whole image before the size check below could
    // refuse it (3D_E-1035), and does not notice when it gets no memory.
    std::size_t memory = 0;
    if (!readExrSize(filePath, width, height, memory))
    {
        return false;
    }
    if (!isMemoryFree(memory))
    {
        Logger::error("Not enough memory for EXR texture: " + filePath);
        return false;
    }

    float* data = nullptr;
    const char* err = nullptr;
    int ret = LoadEXR(&data, &width, &height, filePath.c_str(), &err);

    if (ret != TINYEXR_SUCCESS)
    {
        std::string errMsg = err ? err : "unknown error";
        Logger::error("Failed to load EXR texture: " + filePath + " — " + errMsg);
        FreeEXRErrorMessage(err);
        return false;
    }
    const std::unique_ptr<float, ExrPixelsDeleter> owner(data);

    // Validate dimensions
    if (!validTextureSize(width, height))
    {
        Logger::error("EXR texture dimensions invalid or too large: " + filePath);
        return false;
    }

    // LoadEXR returns RGBA float data.
    // EXR images are stored top-to-bottom; flip vertically to match OpenGL convention.
    const size_t rowSize = static_cast<size_t>(width) * 4;
    rgba.resize(rowSize * static_cast<size_t>(height));
    for (int y = 0; y < height; y++)
    {
        std::memcpy(rgba.data() + static_cast<size_t>(height - 1 - y) * rowSize,
                    data + static_cast<size_t>(y) * rowSize, rowSize * sizeof(float));
    }
    return true;
}

bool Texture::decodeExr(const std::string& filePath, int& width, int& height,
                        std::vector<float>& rgba)
{
    return loadOrRefuse("Texture", filePath,
                        [&] { return readExrPixels(filePath, width, height, rgba); });
}

bool Texture::loadFromExr(const std::string& filePath)
{
    // Note: releaseGpuTexture() already called by loadFromFile() caller
    std::vector<float> data;
    if (!decodeExr(filePath, m_width, m_height, data))
        return false;

    // HDR float RGBA: rows are always 4-byte aligned.
    if (!createAndUpload(GL_RGBA16F, GL_RGBA, GL_FLOAT, data.data(),
                         static_cast<std::size_t>(m_width) * 4 * sizeof(float)))
    {
        return false;
    }

    Logger::debug("EXR texture loaded: " + filePath + " ("
        + std::to_string(m_width) + "x" + std::to_string(m_height)
        + ", RGBA float → RGBA16F)");

    return true;
}

void Texture::createSolidColor(unsigned char r, unsigned char g, unsigned char b)
{
    releaseGpuTexture();
    unsigned char pixel[3] = {r, g, b};

    // Create 1x1 texture with DSA (immutable storage)
    glCreateTextures(GL_TEXTURE_2D, 1, &m_textureId);
    m_contentId = nextContentId();

    glTextureParameteri(m_textureId, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(m_textureId, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureStorage2D(m_textureId, 1, GL_RGB8, 1, 1);
    glTextureSubImage2D(m_textureId, 0, 0, 0, 1, 1, GL_RGB, GL_UNSIGNED_BYTE, pixel);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    m_width = 1;
    m_height = 1;
}

void Texture::bind(unsigned int unit) const
{
    glBindTextureUnit(unit, m_textureId);
}

void Texture::unbind(unsigned int unit)
{
    glBindTextureUnit(unit, 0);
}

GLuint Texture::getId() const
{
    return m_textureId;
}

int Texture::getWidth() const
{
    return m_width;
}

int Texture::getHeight() const
{
    return m_height;
}

bool Texture::isLoaded() const
{
    return m_textureId != 0;
}

/// Texture::generateNormalFromHeight(), but it may throw.
static std::shared_ptr<Texture> readNormalFromHeight(const std::string& heightMapPath,
                                                     float strength)
{
    // Read the height map top row first, as stored: loadFromMemory below flips
    // the generated rows into OpenGL's bottom-up order, the same single flip
    // loadFromFile gives the albedo. Flipping here as well put the bumps upside
    // down against the albedo (3D_E-0874).
    stbi_set_flip_vertically_on_load_thread(false);
    int w = 0;
    int h = 0;
    int channels = 0;
    noteRunInput(heightMapPath);
    StbPixels<unsigned char> heightData(
        stbi_load(heightMapPath.c_str(), &w, &h, &channels, 1));
    if (!heightData)
    {
        Logger::error("Failed to load height map for normal generation: " + heightMapPath);
        return nullptr;
    }

    // Refuse an oversize map here: past the limit, w * h * 3 overflows an int.
    if (!validTextureSize(w, h))
    {
        Logger::error("Height map dimensions invalid or too large: " + heightMapPath);
        return nullptr;
    }

    // Generate normal map using Sobel filter on height gradients
    const unsigned char* heights = heightData.get();
    std::vector<unsigned char> normalData(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);

    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            // Sample heights with wrapping (for tileable textures)
            auto sample = [&](int sx, int sy) -> float
            {
                sx = ((sx % w) + w) % w;
                sy = ((sy % h) + h) % h;
                return static_cast<float>(heights[sy * w + sx]) / 255.0f;
            };

            // Sobel filter for X and Y gradients
            float tl = sample(x - 1, y - 1);
            float t  = sample(x,     y - 1);
            float tr = sample(x + 1, y - 1);
            float l  = sample(x - 1, y    );
            float r  = sample(x + 1, y    );
            float bl = sample(x - 1, y + 1);
            float b  = sample(x,     y + 1);
            float br = sample(x + 1, y + 1);

            float dx = (tr + 2.0f * r + br) - (tl + 2.0f * l + bl);
            float dy = (bl + 2.0f * b + br) - (tl + 2.0f * t + tr);

            // Tangent-space normal (-dh/du, -dh/dv, 1), OpenGL convention
            // (green = +v = up the image). Row y + 1 is DOWN the image, so dy
            // is -dh/dv and enters with a plus sign.
            float nx = -dx * strength;
            float ny = dy * strength;
            float nz = 1.0f;
            float len = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= len;
            ny /= len;
            nz /= len;

            // Encode from [-1,1] to [0,255]
            size_t idx = static_cast<size_t>((y * w + x) * 3);
            normalData[idx + 0] = static_cast<unsigned char>((nx * 0.5f + 0.5f) * 255.0f);
            normalData[idx + 1] = static_cast<unsigned char>((ny * 0.5f + 0.5f) * 255.0f);
            normalData[idx + 2] = static_cast<unsigned char>((nz * 0.5f + 0.5f) * 255.0f);
        }
    }

    heightData.reset();

    // Create the texture from the generated normal data
    auto normalTex = std::make_shared<Texture>();
    if (!normalTex->loadFromMemory(normalData.data(), w, h, 3, true))
    {
        Logger::error("Failed to create normal map texture from height: " + heightMapPath);
        return nullptr;
    }

    Logger::info("Generated normal map from height: " + heightMapPath
        + " (" + std::to_string(w) + "x" + std::to_string(h) + ", strength=" + std::to_string(strength) + ")");
    return normalTex;
}

std::shared_ptr<Texture> Texture::generateNormalFromHeight(
    const std::string& heightMapPath, float strength)
{
    return loadOrRefuse("Texture", heightMapPath,
                        [&] { return readNormalFromHeight(heightMapPath, strength); });
}

void Texture::setFilterMode(TextureFilterMode mode)
{
    // Kept even with nothing loaded: the next upload applies it.
    m_filterMode = mode;
    if (m_textureId != 0)
    {
        applyFilterMode();
    }
}

void Texture::applyFilterMode()
{
    switch (m_filterMode)
    {
        case TextureFilterMode::NEAREST:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
            break;
        case TextureFilterMode::LINEAR:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
            break;
        case TextureFilterMode::TRILINEAR:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
            break;
        case TextureFilterMode::ANISOTROPIC_4X:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 4.0f);
            break;
        case TextureFilterMode::ANISOTROPIC_8X:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 8.0f);
            break;
        case TextureFilterMode::ANISOTROPIC_16X:
            glTextureParameteri(m_textureId, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(m_textureId, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameterf(m_textureId, GL_TEXTURE_MAX_ANISOTROPY, 16.0f);
            break;
    }
}

TextureFilterMode Texture::getFilterMode() const
{
    return m_filterMode;
}

} // namespace Vestige
