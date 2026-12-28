// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file texture.h
/// @brief OpenGL texture loading and management.
#pragma once

#include <glad/gl.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Texture filtering mode.
enum class TextureFilterMode
{
    NEAREST,           ///< Point sampling (pixelated).
    LINEAR,            ///< Bilinear filtering.
    TRILINEAR,         ///< Trilinear filtering (linear + mipmap blending). Default.
    ANISOTROPIC_4X,    ///< 4x anisotropic filtering.
    ANISOTROPIC_8X,    ///< 8x anisotropic filtering.
    ANISOTROPIC_16X    ///< 16x anisotropic filtering.
};

/// @brief Loads and manages an OpenGL 2D texture.
class Texture
{
public:
    Texture();
    ~Texture();

    // Non-copyable (owns GPU resource)
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    // Movable
    Texture(Texture&& other) noexcept;
    Texture& operator=(Texture&& other) noexcept;

    /// @brief Loads a texture from an image file (PNG, JPG, BMP, TGA).
    /// @param filePath Path to the image file.
    /// @param linear If true, load as linear data (normal/height/metallic-roughness maps).
    ///               If false (default), load as sRGB color data (albedo/emissive/diffuse).
    /// @return True if loading succeeded.
    bool loadFromFile(const std::string& filePath, bool linear = false);

    /// @brief Loads a texture from compressed image data in memory (PNG, JPEG, etc.).
    /// @param compressedData Pointer to the compressed image bytes.
    /// @param dataSize Size of the compressed data in bytes.
    /// @param linear If true, load as linear data; if false, load as sRGB.
    /// @return True if loading succeeded.
    bool loadFromMemory(const unsigned char* compressedData, size_t dataSize,
                        bool linear = false);

    /// @brief Loads a texture from raw, pre-decoded pixel data.
    /// @param rawData Pointer to the raw pixel data.
    /// @param width Image width in pixels.
    /// @param height Image height in pixels.
    /// @param channels Number of color channels (1, 3, or 4).
    /// @param linear If true, load as linear data; if false, load as sRGB.
    /// @return True if loading succeeded.
    bool loadFromMemory(const unsigned char* rawData, int width, int height,
                        int channels, bool linear = false);

    /// @brief Creates a solid 1x1 color texture.
    /// @param r Red component (0-255).
    /// @param g Green component (0-255).
    /// @param b Blue component (0-255).
    void createSolidColor(unsigned char r, unsigned char g, unsigned char b);

    /// @brief Binds this texture to a texture unit.
    /// @param unit Texture unit index (0 = GL_TEXTURE0, etc.).
    void bind(unsigned int unit = 0) const;

    /// @brief Unbinds the texture from the given unit.
    /// @param unit Texture unit index.
    static void unbind(unsigned int unit = 0);

    /// @brief Gets the OpenGL texture ID.
    GLuint getId() const;

    /// @brief Identifies the pixels last uploaded: unique for each upload in
    ///        this process, 0 before the first. A reload may get back the same
    ///        GL id, so a cache keyed on the contents uses this instead.
    uint64_t getContentId() const { return m_contentId; }

    /// @brief Gets the texture width in pixels.
    int getWidth() const;

    /// @brief Gets the texture height in pixels.
    int getHeight() const;

    /// @brief Checks if a texture is loaded.
    bool isLoaded() const;

    /// @brief Sets the texture filtering mode. It is kept across a reload,
    ///        and one set before anything is loaded applies to that load.
    /// @param mode The desired filter mode.
    void setFilterMode(TextureFilterMode mode);

    /// @brief Gets the current texture filtering mode.
    TextureFilterMode getFilterMode() const;

    /// @brief Generates a normal map from a height map texture on the CPU.
    /// Computes per-pixel normals using Sobel-filtered height gradients.
    /// @param heightMapPath Path to the height map image file.
    /// @param strength Normal map strength (higher = more pronounced bumps).
    /// @return A new Texture containing the generated normal map, or nullptr on failure.
    static std::shared_ptr<Texture> generateNormalFromHeight(
        const std::string& heightMapPath, float strength = 8.0f);

    /// @brief Decodes an EXR file to RGBA float pixels, rows flipped bottom-to-top
    ///        for OpenGL. The CPU half of EXR loading; needs no GL context.
    /// @param filePath Path to the EXR file.
    /// @param width Receives the image width in pixels.
    /// @param height Receives the image height in pixels.
    /// @param rgba Receives width * height * 4 floats.
    /// @return False if the file fails to decode or is outside 1..16384 on either axis.
    static bool decodeExr(const std::string& filePath, int& width, int& height,
                          std::vector<float>& rgba);

    /// @brief Reads an image file's width and height from its header, without
    ///        decoding the image.
    /// @param isFloat Receives whether it is an EXR file, whose pixels are floats.
    /// @return False when they cannot be read, or for an EXR file that
    ///         decodeExr() refuses by its header; the log then says why.
    static bool readFileSize(const std::string& filePath, int& width, int& height, bool& isFloat);

private:
    /// @brief loadFromFile() and loadFromMemory(), but they may throw.
    bool readFile(const std::string& filePath, bool linear);
    bool readMemory(const unsigned char* compressedData, size_t dataSize, bool linear);
    bool loadFromExr(const std::string& filePath);

    /// @brief Deletes any existing GPU texture before re-creation.
    void releaseGpuTexture();

    /// @brief Selects the appropriate internal format based on channels and sRGB flag.
    static GLenum selectInternalFormat(int channels, bool linear);

    /// @brief 3D_E-0870 — the one create-and-upload step every load path
    ///        calls: creates the texture (repeat wrap, the filter mode last
    ///        set, full mip chain) at m_width x m_height, uploads @a pixels
    ///        as level 0 and generates the mips.
    /// @param rowBytes Bytes in one row of @a pixels. Rows that are not a
    ///        multiple of 4 bytes are uploaded with GL_UNPACK_ALIGNMENT 1;
    ///        the default of 4 would shear them into diagonal bands.
    /// @return False, with no texture kept, when GL could not allocate the
    ///         storage (out of GPU memory, for one).
    bool createAndUpload(GLenum internalFormat, GLenum dataFormat, GLenum dataType,
                         const void* pixels, std::size_t rowBytes);

    /// @brief The steps after an 8-bit stb decode, shared by loadFromFile and
    ///        the compressed loadFromMemory: checks m_width x m_height,
    ///        uploads @a data, frees it with stbi_image_free and logs the load.
    /// @param source Names the image in log lines.
    /// @return False, with the size reset to 0, when the size is invalid or
    ///         the upload fails.
    bool uploadDecoded(unsigned char* data, int channels, bool linear, const std::string& source);

    /// @brief Sets the loaded texture's GL filtering to m_filterMode.
    void applyFilterMode();

    GLuint m_textureId;
    uint64_t m_contentId = 0;  ///< See getContentId()
    int m_width;
    int m_height;
    TextureFilterMode m_filterMode = TextureFilterMode::TRILINEAR;
};

/// @brief Creates a @p size x @p size texture from tightly packed 8-bit
///        @p pixels, with a full mip chain, repeat wrapping and trilinear
///        filtering. For procedural tiling textures held as a bare GL name.
/// @param internalFormat Storage format, such as GL_R8, GL_RG8 or GL_RGB8.
/// @param dataFormat Layout of @p pixels: GL_RED, GL_RG, GL_RGB or GL_RGBA.
/// @return The new texture name; the caller deletes it.
GLuint createRepeatingTexture(GLenum internalFormat, GLenum dataFormat, int size,
                              const unsigned char* pixels);

} // namespace Vestige
