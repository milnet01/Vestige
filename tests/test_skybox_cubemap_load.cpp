// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_skybox_cubemap_load.cpp
/// @brief 3D_E-0825 — Skybox::loadCubemap must expand 1- and 2-channel faces
///        to RGBA and refuse faces whose size differs from the first.

#include "gl_test_fixture.h"
#include "test_helpers.h"

#include "renderer/skybox.h"
#include "core/logger.h"

#include <gtest/gtest.h>

#include <glad/gl.h>
#include <stb_image_write.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Vestige::Test
{

namespace
{

constexpr int kFaceW = 3;  // odd width: an RGB upload would be misaligned
constexpr int kFaceH = 3;  // square: GL needs a complete cube

/// Writes a grey single-channel PNG whose pixels are base, base+1, ...
std::string writeGreyFace(const std::string& name, int w, int h, uint8_t base)
{
    std::vector<uint8_t> pixels(static_cast<size_t>(w * h));
    for (size_t i = 0; i < pixels.size(); ++i)
    {
        pixels[i] = static_cast<uint8_t>(base + i);
    }
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_cube_" + name + "_" + Testing::vestigeTestStamp() + ".png")).string();
    EXPECT_NE(stbi_write_png(path.c_str(), w, h, 1, pixels.data(), w), 0);
    return path;
}

std::vector<char> readAll(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::vector<char>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/// Writes a 1x1 PNG whose header claims w x h. stb_image reads the size
/// from the header and does not check chunk CRCs, so stbi_info reports
/// w x h while a decode fails for want of pixel data.
std::string writeFakeHeaderFace(const std::string& name, uint32_t w, uint32_t h)
{
    const std::string path = writeGreyFace(name, 1, 1, 7);
    std::vector<char> bytes = readAll(path);
    // Signature (8), IHDR length (4), "IHDR" (4), then width and height big-endian.
    for (int i = 0; i < 4; ++i)
    {
        bytes[16 + i] = static_cast<char>((w >> (24 - 8 * i)) & 0xFF);
        bytes[20 + i] = static_cast<char>((h >> (24 - 8 * i)) & 0xFF);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return path;
}

bool logHas(const std::string& needle)
{
    for (const auto& e : Logger::getEntries())
    {
        if (e.message.find(needle) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

}  // namespace

class SkyboxCubemapLoadTest : public GLTestFixture {};

TEST_F(SkyboxCubemapLoadTest, GreyFacesReadBackAsGrey)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        faces.push_back(writeGreyFace("f" + std::to_string(f), kFaceW, kFaceH,
                                      static_cast<uint8_t>(10 + f * 20)));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Skybox skybox;
    ASSERT_TRUE(skybox.loadCubemap(faces));

    constexpr size_t kFaceBytes = static_cast<size_t>(kFaceW * kFaceH * 4);
    std::vector<uint8_t> all(kFaceBytes * 6, 0);
    while (glGetError() != GL_NO_ERROR) {}  // drop errors from before the read
    glGetTextureImage(skybox.getTextureId(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                      static_cast<GLsizei>(all.size()), all.data());
    ASSERT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    for (int f = 0; f < 6; ++f)
    {
        const uint8_t* rgba = all.data() + static_cast<size_t>(f) * kFaceBytes;
        for (int i = 0; i < kFaceW * kFaceH; ++i)
        {
            const uint8_t grey = static_cast<uint8_t>(10 + f * 20 + i);
            EXPECT_EQ(rgba[i * 4 + 0], grey) << "face " << f << " px " << i;
            EXPECT_EQ(rgba[i * 4 + 1], grey) << "face " << f << " px " << i;
            EXPECT_EQ(rgba[i * 4 + 2], grey) << "face " << f << " px " << i;
        }
    }
}

TEST_F(SkyboxCubemapLoadTest, RejectsFaceWithDifferentSize)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        const int w = (f == 3) ? kFaceW + 1 : kFaceW;
        faces.push_back(writeGreyFace("m" + std::to_string(f), w, kFaceH, 5));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Skybox skybox;
    EXPECT_FALSE(skybox.loadCubemap(faces));
}


// 3D_E-1288 C-514: a non-square face made glTextureStorage2D fail on the cube
// map, yet loadCubemap reported success with a blank sky.
TEST_F(SkyboxCubemapLoadTest, RejectsNonSquareFaces)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        faces.push_back(writeGreyFace("ns" + std::to_string(f), kFaceW + 1, kFaceH, 5));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Skybox skybox;
    while (glGetError() != GL_NO_ERROR) {}
    EXPECT_FALSE(skybox.loadCubemap(faces));
    EXPECT_FALSE(skybox.hasTexture());
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
}

TEST_F(SkyboxCubemapLoadTest, FaceSizeCaps)
{
    EXPECT_TRUE(Skybox::cubemapFaceSizeAcceptable(1, 1));
    EXPECT_TRUE(Skybox::cubemapFaceSizeAcceptable(2048, 2048));
    EXPECT_FALSE(Skybox::cubemapFaceSizeAcceptable(4, 3));
    EXPECT_FALSE(Skybox::cubemapFaceSizeAcceptable(0, 0));
    EXPECT_FALSE(Skybox::cubemapFaceSizeAcceptable(16384, 16384)) << "past the pixel cap";
}

// 3D_E-0874 lane 04: a second loadCubemap created a new texture without
// deleting the first, leaking it on every sky change.
TEST_F(SkyboxCubemapLoadTest, ReloadDeletesThePreviousCubemap)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        faces.push_back(writeGreyFace("r" + std::to_string(f), kFaceW, kFaceH, 9));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Skybox skybox;
    ASSERT_TRUE(skybox.loadCubemap(faces));
    const GLuint first = skybox.getTextureId();
    ASSERT_TRUE(skybox.loadCubemap(faces));
    EXPECT_NE(skybox.getTextureId(), 0u);
    EXPECT_FALSE(glIsTexture(first) && first != skybox.getTextureId())
        << "the first cubemap is still alive after the reload";
}

// A reload that fails part way must leave the sky it had, not report a texture
// while holding none.
TEST_F(SkyboxCubemapLoadTest, FailedReloadKeepsThePreviousSky)
{
    std::vector<std::string> good;
    std::vector<std::string> bad;
    for (int f = 0; f < 6; ++f)
    {
        good.push_back(writeGreyFace("g" + std::to_string(f), kFaceW, kFaceH, 9));
        bad.push_back(writeGreyFace("b" + std::to_string(f),
                                    (f == 4) ? kFaceW + 1 : kFaceW, kFaceH, 9));
    }
    const Testing::ScopedTempFiles cleanupGood(good);
    const Testing::ScopedTempFiles cleanupBad(bad);

    Skybox skybox;
    ASSERT_TRUE(skybox.loadCubemap(good));
    const GLuint before = skybox.getTextureId();
    EXPECT_FALSE(skybox.loadCubemap(bad));
    EXPECT_TRUE(skybox.hasTexture());
    EXPECT_EQ(skybox.getTextureId(), before);
    EXPECT_TRUE(glIsTexture(skybox.getTextureId())) << "hasTexture() is true but the texture is gone";
}

// 3D_E-1380: a face whose header names a square larger than the caps is
// refused from its header, before any decode.
TEST_F(SkyboxCubemapLoadTest, OversizedFaceIsRefusedFromItsHeader)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        faces.push_back(writeFakeHeaderFace("big" + std::to_string(f), 6000, 6000));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Logger::clearEntries();
    Skybox skybox;
    EXPECT_FALSE(skybox.loadCubemap(faces));
    EXPECT_FALSE(skybox.hasTexture());
    EXPECT_TRUE(logHas("is not square or is too large"))
        << "the header size check did not refuse the face";
}

// 3D_E-1380: a face whose header size differs from face 0's is refused by
// the header pass; the decode never runs (this face could not be decoded).
TEST_F(SkyboxCubemapLoadTest, DifferentHeaderSizeIsRefusedBeforeDecoding)
{
    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        faces.push_back((f == 1)
            ? writeFakeHeaderFace("hd" + std::to_string(f), kFaceW + 1, kFaceH + 1)
            : writeGreyFace("hd" + std::to_string(f), kFaceW, kFaceH, 5));
    }
    const Testing::ScopedTempFiles cleanup(faces);

    Logger::clearEntries();
    Skybox skybox;
    EXPECT_FALSE(skybox.loadCubemap(faces));
    EXPECT_TRUE(logHas("Cubemap face size differs from the first face"));
    EXPECT_FALSE(logHas("Failed to load cubemap face"))
        << "the header pass let the face through to a decode";
}

#ifndef _WIN32
namespace
{

/// Serves one payload per open of a FIFO, in order, so a file reads as one
/// image to stbi_info and another to stbi_load. Each open is awaited until
/// stop is set; the write end stays open until the reader closes, so the
/// next payload reaches the next open and not the previous reader.
void serveFifo(const std::string& path, std::vector<std::vector<char>> payloads,
               const std::atomic<bool>& stop)
{
    // Linux gives a user with many pipes open new ones of a page or two. The
    // write then blocks, and fails once the reader has its header and closes.
    // Unmasked, that would kill the test program; the reader needs no more.
    sigset_t pipeSignal;
    sigemptyset(&pipeSignal);
    sigaddset(&pipeSignal, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipeSignal, nullptr);

    for (const auto& payload : payloads)
    {
        int fd = -1;
        while (fd < 0 && !stop.load())
        {
            fd = ::open(path.c_str(), O_WRONLY | O_NONBLOCK);
            if (fd < 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        if (fd < 0)
        {
            return;
        }
        ::fcntl(fd, F_SETFL, 0);
        const ssize_t written = ::write(fd, payload.data(), payload.size());
        (void)written;
        pollfd pfd{fd, 0, 0};
        while (!stop.load())
        {
            if (::poll(&pfd, 1, 5) > 0 && (pfd.revents & (POLLERR | POLLHUP)) != 0)
            {
                break;
            }
        }
        ::close(fd);
    }
}

}  // namespace

// 3D_E-1380: a face that changes between the header read and the decode
// must be refused, not stored at the decoded size the header checks never saw.
TEST_F(SkyboxCubemapLoadTest, FaceDecodedAtAnotherSizeThanItsHeaderIsRefused)
{
    Testing::ScopedTempFiles cleanup;
    const std::string headerPng = writeGreyFace("fifo_hdr", kFaceW, kFaceH, 3);
    cleanup.add(headerPng);
    const std::string decodePng = writeGreyFace("fifo_dec", kFaceW - 1, kFaceH - 1, 3);
    cleanup.add(decodePng);
    // stdio asks a pipe for whole buffers and blocks until it has them, so
    // each PNG is padded past what a read asks for (stb stops at IEND).
    std::vector<std::vector<char>> payloads{readAll(headerPng), readAll(decodePng)};
    for (auto& payload : payloads)
    {
        payload.resize(32768, 0);
    }

    std::vector<std::string> faces;
    for (int f = 0; f < 6; ++f)
    {
        const std::string path = (std::filesystem::temp_directory_path()
            / ("vestige_cube_fifo" + std::to_string(f) + "_"
               + Testing::vestigeTestStamp())).string();
        ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);
        cleanup.add(path);
        faces.push_back(path);
    }

    std::atomic<bool> stop{false};
    std::vector<std::thread> servers;
    for (const auto& face : faces)
    {
        servers.emplace_back(serveFifo, face, payloads, std::cref(stop));
    }

    Skybox skybox;
    const bool loaded = skybox.loadCubemap(faces);
    stop.store(true);
    for (auto& server : servers)
    {
        server.join();
    }

    EXPECT_FALSE(loaded) << "a face decoded at a size its header never named was stored";
    EXPECT_FALSE(skybox.hasTexture());
}
#endif

}  // namespace Vestige::Test
