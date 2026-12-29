// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cube_loader_hardening.cpp
/// @brief Phase 10.9 Slice 5 D3 — pin CubeLoader's path-sandbox
///        choke-point. The 128 MB file-size cap is delegated to
///        `JsonSizeCap::loadTextFileWithSizeCap` (covered by its own
///        tests); this file pins the new cube-side wiring.

#include <gtest/gtest.h>
#include "utils/cube_loader.h"
#include "core/logger.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::CubeLoaderHardening::Test
{

constexpr const char* kMinimalCube =
    "TITLE \"identity\"\n"
    "LUT_3D_SIZE 2\n"
    "0 0 0\n"
    "1 0 0\n"
    "0 1 0\n"
    "1 1 0\n"
    "0 0 1\n"
    "1 0 1\n"
    "0 1 1\n"
    "1 1 1\n";

class CubeLoaderHardeningTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_insidePath;
    fs::path m_outsidePath;

    void SetUp() override
    {
        // Reset process-wide sandbox up-front so a prior test's residual
        // roots can never leak into this fixture (symmetric with TearDown).
        CubeLoader::setSandboxRoots({});
        m_root = fs::temp_directory_path()
               / ("vestige_cube_hardening_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets");
        fs::create_directories(m_root / "outside");
        std::ofstream{m_root / "assets" / "ok.cube"} << kMinimalCube;
        std::ofstream{m_root / "outside" / "evil.cube"} << kMinimalCube;
        m_insidePath  = m_root / "assets" / "ok.cube";
        m_outsidePath = m_root / "outside" / "evil.cube";
        Logger::clearEntries();
    }

    void TearDown() override
    {
        // Reset process-wide sandbox + log buffer so subsequent tests
        // never see this fixture's residual state.
        CubeLoader::setSandboxRoots({});
        Logger::clearEntries();
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
};

TEST_F(CubeLoaderHardeningTest, SettingNoSandboxRootsClearsThem_D3)
{
    CubeLoader::setSandboxRoots({m_root / "assets"});
    CubeLoader::setSandboxRoots({});
    EXPECT_TRUE(CubeLoader::getSandboxRoots().empty());
}

TEST_F(CubeLoaderHardeningTest, SetSandboxRootsRecordsRoots_D3)
{
    CubeLoader::setSandboxRoots({m_root / "assets"});
    ASSERT_EQ(CubeLoader::getSandboxRoots().size(), 1u);
    EXPECT_EQ(CubeLoader::getSandboxRoots()[0], m_root / "assets");
}

TEST_F(CubeLoaderHardeningTest, LoadOutsideRootReturnsEmpty_D3)
{
    CubeLoader::setSandboxRoots({m_root / "assets"});
    CubeData data = CubeLoader::load(m_outsidePath.string());
    EXPECT_EQ(data.size, 0);
    EXPECT_TRUE(data.rgbaData.empty());
}

TEST_F(CubeLoaderHardeningTest, LoadInsideRootSucceeds_D3)
{
    CubeLoader::setSandboxRoots({m_root / "assets"});
    CubeData data = CubeLoader::load(m_insidePath.string());
    EXPECT_EQ(data.size, 2);
    // RGBA8 for 2³ = 8 entries × 4 bytes.
    EXPECT_EQ(data.rgbaData.size(), 32u);
    EXPECT_EQ(data.title, "identity");
}

TEST_F(CubeLoaderHardeningTest, NoSandboxConfiguredAcceptsAnyPath_D3)
{
    // Sandbox disabled — outside path is forwarded to the size-cap +
    // parse path. The file is well-formed and fits the cap, so it loads.
    CubeLoader::setSandboxRoots({});
    CubeData data = CubeLoader::load(m_outsidePath.string());
    EXPECT_EQ(data.size, 2);
    EXPECT_TRUE(CubeLoader::getSandboxRoots().empty());
}

TEST_F(CubeLoaderHardeningTest, BareTitleLineDoesNotThrow)
{
    const fs::path path = m_root / "assets" / "bare_title.cube";
    std::ofstream{path} << "TITLE\nLUT_3D_SIZE 2\n";
    EXPECT_NO_THROW(CubeLoader::load(path.string()));
}

TEST_F(CubeLoaderHardeningTest, BareSizeLineDoesNotThrow)
{
    const fs::path path = m_root / "assets" / "bare_size.cube";
    std::ofstream{path} << "LUT_3D_SIZE";
    CubeData data;
    EXPECT_NO_THROW(data = CubeLoader::load(path.string()));
    EXPECT_EQ(data.size, 0);
}

TEST_F(CubeLoaderHardeningTest, InputRangeOtherThanZeroToOneWarns)
{
    const auto warningsFor = [this](const std::string& domain)
    {
        const fs::path path = m_root / "assets" / "domain.cube";
        std::ofstream{path} << domain << kMinimalCube;
        Logger::clearEntries();
        EXPECT_EQ(CubeLoader::load(path.string()).size, 2);
        size_t count = 0;
        for (const LogEntry& entry : Logger::getEntries())
        {
            count += entry.message.find("input range") != std::string::npos;
        }
        return count;
    };
    EXPECT_EQ(warningsFor("DOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n"), 0u);
    EXPECT_EQ(warningsFor("DOMAIN_MIN 0 0 0\nDOMAIN_MAX 4 4 4\n"), 1u);
    EXPECT_EQ(warningsFor("DOMAIN_MIN 0 -0.5 0\nDOMAIN_MAX 1 1 1\n"), 1u);
    EXPECT_EQ(warningsFor("LUT_3D_INPUT_RANGE 0.0 1.0\n"), 0u);
    EXPECT_EQ(warningsFor("LUT_3D_INPUT_RANGE 0.0 4.0\n"), 1u);
    EXPECT_EQ(warningsFor("LUT_3D_INPUT_RANGE -0.5 1.0\n"), 1u);
}

TEST_F(CubeLoaderHardeningTest, OnlyAPathTheUserChoseMayLieOutsideTheRoots_1609)
{
    CubeLoader::setSandboxRoots({m_root / "assets"});
    EXPECT_EQ(CubeLoader::load(m_outsidePath.string()).size, 0);
    EXPECT_EQ(CubeLoader::load(m_outsidePath.string(), CubeFileSource::USER_CHOICE).size, 2);

    // The other checks still hold for it.
    std::ofstream{m_outsidePath} << "LUT_3D_SIZE 2\n0 0 0\n";
    EXPECT_EQ(CubeLoader::load(m_outsidePath.string(), CubeFileSource::USER_CHOICE).size, 0);
    std::ofstream{m_outsidePath} << "LUT_3D_SIZE 129\n0 0 0\n";
    EXPECT_EQ(CubeLoader::load(m_outsidePath.string(), CubeFileSource::USER_CHOICE).size, 0);
}

TEST_F(CubeLoaderHardeningTest, UnquotedTitleKeepsNoLineEnding)
{
    const fs::path path = m_root / "assets" / "crlf.cube";
    std::ofstream{path, std::ios::binary} << "TITLE plain\r\nLUT_3D_SIZE 2\r\n"
        "0 0 0\r\n1 0 0\r\n0 1 0\r\n1 1 0\r\n0 0 1\r\n1 0 1\r\n0 1 1\r\n1 1 1\r\n";
    CubeData data = CubeLoader::load(path.string());
    EXPECT_EQ(data.title, "plain");
}

}  // namespace Vestige::CubeLoaderHardening::Test
