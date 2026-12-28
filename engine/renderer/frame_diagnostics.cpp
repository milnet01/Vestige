// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file frame_diagnostics.cpp
/// @brief Frame capture and diagnostic report implementation.
#include "renderer/frame_diagnostics.h"
#include "core/logger.h"

#include <glad/gl.h>
#include <stb_image_write.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace Vestige
{

/// @brief Generates a timestamped filename base (no extension).
static std::string generateFilenameBase(const std::string& dir)
{
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;

    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif

    std::ostringstream oss;
    oss << dir << "/vestige_diag_"
        << std::put_time(&tm, "%Y%m%d_%H%M%S")
        << "_" << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

/// Luminance histogram buckets: bucket i holds (upper edge i-1, upper edge i],
/// the first from 0 and the last taking everything above the edge before it.
constexpr std::array<float, 5> HISTOGRAM_UPPER_EDGES = {0.05f, 0.20f, 0.50f, 0.80f, 1.00f};
constexpr std::array<const char*, 5> HISTOGRAM_NAMES = {
    "very dark", "dark", "mid", "bright", "very bright"};

/// @brief Computes brightness statistics from RGB pixel data.
struct PixelStats
{
    float avgBrightness = 0.0f;
    float minBrightness = 1.0f;
    float maxBrightness = 0.0f;
    float histogramPct[HISTOGRAM_UPPER_EDGES.size()] = {};
    float percentBlack = 0.0f;    // < 0.01
    float percentWhite = 0.0f;    // > 0.99
};

static PixelStats computePixelStats(const std::vector<unsigned char>& pixels,
                                     int width, int height)
{
    PixelStats stats;
    int totalPixels = width * height;
    if (totalPixels == 0)
    {
        return stats;
    }

    double brightnessSum = 0.0;
    int histogram[HISTOGRAM_UPPER_EDGES.size()] = {};
    int blackCount = 0;
    int whiteCount = 0;

    for (int i = 0; i < totalPixels; i++)
    {
        int idx = i * 3;
        // BT.709 luminance from sRGB values
        float r = static_cast<float>(pixels[static_cast<size_t>(idx)]) / 255.0f;
        float g = static_cast<float>(pixels[static_cast<size_t>(idx + 1)]) / 255.0f;
        float b = static_cast<float>(pixels[static_cast<size_t>(idx + 2)]) / 255.0f;
        float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;

        brightnessSum += static_cast<double>(lum);
        if (lum < stats.minBrightness) stats.minBrightness = lum;
        if (lum > stats.maxBrightness) stats.maxBrightness = lum;

        if (lum < 0.01f) blackCount++;
        if (lum > 0.99f) whiteCount++;

        size_t bucket = 0;
        while (bucket + 1 < HISTOGRAM_UPPER_EDGES.size() && lum > HISTOGRAM_UPPER_EDGES[bucket])
        {
            ++bucket;
        }
        histogram[bucket]++;
    }

    stats.avgBrightness = static_cast<float>(brightnessSum / totalPixels);
    stats.percentBlack = 100.0f * static_cast<float>(blackCount) / static_cast<float>(totalPixels);
    stats.percentWhite = 100.0f * static_cast<float>(whiteCount) / static_cast<float>(totalPixels);

    for (size_t i = 0; i < HISTOGRAM_UPPER_EDGES.size(); i++)
    {
        stats.histogramPct[i] = 100.0f * static_cast<float>(histogram[i])
                                / static_cast<float>(totalPixels);
    }

    return stats;
}

static const char* antiAliasModeStr(AntiAliasMode mode)
{
    switch (mode)
    {
        case AntiAliasMode::NONE:    return "None";
        case AntiAliasMode::MSAA_4X: return "MSAA 4x";
        case AntiAliasMode::TAA:     return "TAA";
        case AntiAliasMode::SMAA:    return "SMAA";
        case AntiAliasMode::FXAA:    return "FXAA";
    }
    return "Unknown";
}

/// @brief Reads the default framebuffer as top-down RGB8 rows.
static std::vector<unsigned char> readFramebufferRgb(int w, int h)
{
    std::vector<unsigned char> pixels(static_cast<size_t>(w * h * 3));

    // Tight RGB rows for the read; the caller's pack alignment is handed back.
    GLint savedPackAlignment = 4;
    glGetIntegerv(GL_PACK_ALIGNMENT, &savedPackAlignment);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    glPixelStorei(GL_PACK_ALIGNMENT, savedPackAlignment);

    // Flip vertically (OpenGL reads bottom-up, PNG expects top-down)
    int rowBytes = w * 3;
    std::vector<unsigned char> rowBuf(static_cast<size_t>(rowBytes));
    for (int y = 0; y < h / 2; y++)
    {
        unsigned char* top = pixels.data() + y * rowBytes;
        unsigned char* bot = pixels.data() + (h - 1 - y) * rowBytes;
        std::memcpy(rowBuf.data(), top, static_cast<size_t>(rowBytes));
        std::memcpy(top, bot, static_cast<size_t>(rowBytes));
        std::memcpy(bot, rowBuf.data(), static_cast<size_t>(rowBytes));
    }
    return pixels;
}

bool FrameDiagnostics::writeRgbPng(const std::string& pngPath, int width, int height,
                                   const std::vector<unsigned char>& pixels)
{
    // Encoded in memory first: stbi_write_png reports success however little of
    // the file reached the disk.
    std::string png;
    const auto append = [](void* context, void* data, int size)
    {
        static_cast<std::string*>(context)->append(static_cast<const char*>(data),
                                                   static_cast<size_t>(size));
    };
    if (!stbi_write_png_to_func(append, &png, width, height, 3, pixels.data(), width * 3))
    {
        return false;
    }
    std::ofstream out(pngPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        return false;
    }
    out.write(png.data(), static_cast<std::streamsize>(png.size()));
    out.close();  // a full disk can show only here
    if (!out)
    {
        std::error_code ignore;
        std::filesystem::remove(pngPath, ignore);
        return false;
    }
    return true;
}

bool FrameDiagnostics::savePng(const std::string& pngPath, int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    const std::vector<unsigned char> pixels = readFramebufferRgb(width, height);
    if (!writeRgbPng(pngPath, width, height, pixels))
    {
        Logger::error("FrameDiagnostics: failed to write PNG: " + Logger::fileNameForLog(pngPath));
        return false;
    }
    return true;
}

/// @brief Shared implementation — captures framebuffer and writes PNG + report.
static std::string captureImpl(const Renderer& renderer,
                                const Camera& camera,
                                int windowWidth, int windowHeight,
                                int fps, float deltaTime,
                                const std::string& basePath)
{
    std::string pngPath = basePath + ".png";
    std::string txtPath = basePath + ".txt";

    // --- Read back the framebuffer ---
    int w = windowWidth;
    int h = windowHeight;
    std::vector<unsigned char> pixels = readFramebufferRgb(w, h);

    // Save PNG
    if (!FrameDiagnostics::writeRgbPng(pngPath, w, h, pixels))
    {
        Logger::error("FrameDiagnostics: failed to write PNG: " + Logger::fileNameForLog(pngPath));
        return "";
    }

    // --- Compute pixel statistics ---
    PixelStats pixStats = computePixelStats(pixels, w, h);

    // --- Write text report ---
    const auto& culling = renderer.getCullingStats();
    glm::vec3 camPos = camera.getPosition();
    glm::vec3 camFront = camera.getFront();

    std::ofstream report(txtPath);
    if (!report.is_open())
    {
        Logger::error("FrameDiagnostics: failed to write report: " + Logger::fileNameForLog(txtPath));
        return pngPath;
    }

    report << "=== Vestige Frame Diagnostic Report ===\n\n";

    // Timing
    report << "[Performance]\n";
    report << "  FPS:        " << fps << "\n";
    report << "  Frame time: " << std::fixed << std::setprecision(2)
           << (deltaTime * 1000.0f) << " ms\n";
    report << "  Resolution: " << w << "x" << h << "\n\n";

    // Camera
    report << "[Camera]\n";
    report << "  Position:  (" << std::fixed << std::setprecision(2)
           << camPos.x << ", " << camPos.y << ", " << camPos.z << ")\n";
    report << "  Direction: (" << std::fixed << std::setprecision(3)
           << camFront.x << ", " << camFront.y << ", " << camFront.z << ")\n";
    report << "  FOV:       " << std::fixed << std::setprecision(1)
           << camera.getFov() << " deg\n\n";

    // Render state
    report << "[Render State]\n";
    report << "  Anti-aliasing:  " << antiAliasModeStr(renderer.getAntiAliasMode()) << "\n";
    report << "  Tonemapper:     " << tonemapModeName(renderer.getTonemapMode()) << "\n";
    report << "  Exposure:       " << std::fixed << std::setprecision(2)
           << renderer.getExposure()
           << (renderer.isAutoExposure() ? " (auto)" : " (manual)") << "\n";
    report << "  Wireframe:      " << (renderer.isWireframeMode() ? "ON" : "OFF") << "\n";
    report << "  Bloom:          " << (renderer.isBloomEnabled() ? "ON" : "OFF");
    if (renderer.isBloomEnabled())
    {
        report << " (threshold=" << std::setprecision(2) << renderer.getBloomThreshold()
               << ", intensity=" << renderer.getBloomIntensity() << ")";
    }
    report << "\n";
    report << "  SSAO:           " << (renderer.isSsaoEnabled() ? "ON" : "OFF") << "\n";
    report << "  POM:            " << (renderer.isPomEnabled() ? "ON" : "OFF");
    if (renderer.isPomEnabled())
    {
        report << " (height=" << std::setprecision(2) << renderer.getPomHeightMultiplier() << ")";
    }
    report << "\n";
    report << "  Color grading:  " << (renderer.isColorGradingEnabled()
        ? renderer.getColorGradingPresetName() : "OFF") << "\n";
    report << "  Cascade debug:  " << (renderer.isCascadeDebug() ? "ON" : "OFF") << "\n";
    report << "  HDR debug:      " << (renderer.getDebugMode() == 0 ? "OFF"
                                       : "false-color luminance") << "\n\n";

    // Lighting
    report << "[Lighting]\n";
    report << "  Point lights: " << renderer.getPointLightCount() << "\n";
    report << "  Spot lights:  " << renderer.getSpotLightCount() << "\n\n";

    // Culling & draw calls
    report << "[Rendering]\n";
    // Scene objects only: terrain, vegetation, water and particles draw
    // through their own renderers and are not counted (3D_E-0792).
    report << "  Scene draws: " << culling.drawCalls
           << " (" << culling.instanceBatches << " instanced; terrain, vegetation,"
           << " water and particles not counted)\n";
    report << "  Opaque:      " << culling.culledItems << " / " << culling.totalItems
           << " visible (culled " << (culling.totalItems - culling.culledItems) << ")\n";
    report << "  Transparent: " << culling.transparentCulled << " / " << culling.transparentTotal
           << " visible\n";
    report << "  Shadow casters: " << culling.shadowCastersCulled
           << " / " << culling.shadowCastersTotal << " per cascade (avg)\n\n";

    // Pixel analysis
    report << "[Pixel Analysis] (post-tonemapped sRGB)\n";
    report << "  Avg brightness: " << std::fixed << std::setprecision(3)
           << pixStats.avgBrightness << "\n";
    report << "  Min brightness: " << pixStats.minBrightness << "\n";
    report << "  Max brightness: " << pixStats.maxBrightness << "\n";
    report << "  Black pixels (<1%):  " << std::setprecision(1)
           << pixStats.percentBlack << "%\n";
    report << "  White pixels (>99%): " << pixStats.percentWhite << "%\n";
    report << "  Histogram:\n";
    for (size_t i = 0; i < HISTOGRAM_UPPER_EDGES.size(); i++)
    {
        const float lower = (i == 0) ? 0.0f : HISTOGRAM_UPPER_EDGES[i - 1];
        report << "    [" << std::setprecision(2) << lower << "-" << HISTOGRAM_UPPER_EDGES[i]
               << "] " << std::left << std::setw(12) << (std::string(HISTOGRAM_NAMES[i]) + ":")
               << std::right << std::setprecision(1) << pixStats.histogramPct[i] << "%\n";
    }
    report << "\n";

    report << "Screenshot: " << pngPath << "\n";
    report << "=== End Report ===\n";

    report.close();

    Logger::info("Frame diagnostic saved: " + Logger::fileNameForLog(pngPath));
    if (!report)
    {
        Logger::error("FrameDiagnostics: failed to write report: " + Logger::fileNameForLog(txtPath));
        return pngPath;
    }
    Logger::info("Frame report saved: " + Logger::fileNameForLog(txtPath));

    return pngPath;
}

std::string FrameDiagnostics::defaultOutputDir(const char* home)
{
    if (home != nullptr && *home != '\0')
    {
        return std::string(home) + "/Pictures/Screenshots";
    }
    return (std::filesystem::temp_directory_path() / "vestige_screenshots").string();
}

bool FrameDiagnostics::ensureOutputDir(const std::string& dir)
{
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return !ec && std::filesystem::is_directory(dir, ec);
}

std::string FrameDiagnostics::capture(const Renderer& renderer,
                                       const Camera& camera,
                                       int windowWidth, int windowHeight,
                                       int fps, float deltaTime,
                                       const std::string& outputDir)
{
    // Determine output directory
    std::string dir = outputDir;
    if (dir.empty())
    {
        const char* home = std::getenv("HOME");
        if (home == nullptr || *home == '\0')
        {
            home = std::getenv("USERPROFILE");
        }
        dir = defaultOutputDir(home);
    }
    if (!ensureOutputDir(dir))
    {
        Logger::error("FrameDiagnostics: cannot create output folder: "
            + Logger::fileNameForLog(dir));
        return "";
    }

    std::string basePath = generateFilenameBase(dir);
    return captureImpl(renderer, camera, windowWidth, windowHeight,
                       fps, deltaTime, basePath);
}

std::string FrameDiagnostics::captureNamed(const Renderer& renderer,
                                            const Camera& camera,
                                            int windowWidth, int windowHeight,
                                            int fps, float deltaTime,
                                            const std::string& outputDir,
                                            const std::string& basename)
{
    if (!ensureOutputDir(outputDir))
    {
        return "";
    }
    std::string basePath = outputDir + "/" + basename;
    return captureImpl(renderer, camera, windowWidth, windowHeight,
                       fps, deltaTime, basePath);
}

} // namespace Vestige
