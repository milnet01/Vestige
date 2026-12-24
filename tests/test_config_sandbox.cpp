// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_config_sandbox.cpp
/// @brief Keeps every test away from the user's own settings folder (3D_E-1730).

#include "posix_env_shim.h"
#include "test_helpers.h"
#include "utils/config_path.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace
{

// The variable that moves the default folder. On Linux it is not
// VESTIGE_CONFIG_DIR: that one wins over XDG_CONFIG_HOME, which some tests set.
#ifdef _WIN32
constexpr const char* kConfigVariable = "VESTIGE_CONFIG_DIR";
#else
constexpr const char* kConfigVariable = "XDG_CONFIG_HOME";
#endif

const fs::path& sandboxRoot()
{
    static const fs::path root = fs::temp_directory_path()
        / ("vestige_test_config_" + std::to_string(VESTIGE_GETPID()));
    return root;
}

void useSandbox()
{
    setenv(kConfigVariable, sandboxRoot().string().c_str(), 1);
}

class ConfigSandbox : public ::testing::Environment
{
public:
    void SetUp() override
    {
        std::error_code ec;
        fs::remove_all(sandboxRoot(), ec);
        fs::create_directories(sandboxRoot());
        useSandbox();
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(sandboxRoot(), ec);
    }
};

/// A test may clear the variable when it ends, so each test starts by setting it.
class ConfigSandboxPerTest : public ::testing::EmptyTestEventListener
{
    void OnTestStart(const ::testing::TestInfo& /*test*/) override
    {
        useSandbox();
    }
};

// Registered at static-init, as gl_test_fixture.cpp does: gtest_main owns main().
const bool g_registered = []
{
    ::testing::AddGlobalTestEnvironment(new ConfigSandbox);
    ::testing::UnitTest::GetInstance()->listeners().Append(new ConfigSandboxPerTest);
    return true;
}();

bool isInSandbox(const fs::path& path)
{
    const std::string relative = path.lexically_relative(sandboxRoot()).generic_string();
    return !relative.empty() && relative.rfind("..", 0) != 0;
}

} // namespace

// The two tests run in this order: the first leaves the variable cleared.
TEST(ConfigSandboxTest, ATestStartsInTheScratchFolder_1730)
{
    EXPECT_TRUE(isInSandbox(Vestige::ConfigPath::getConfigDir()))
        << Vestige::ConfigPath::getConfigDir();
    unsetenv(kConfigVariable);
}

TEST(ConfigSandboxTest, TheNextTestIsBackInTheScratchFolder_1730)
{
    EXPECT_TRUE(isInSandbox(Vestige::ConfigPath::getConfigDir()))
        << Vestige::ConfigPath::getConfigDir();
}
