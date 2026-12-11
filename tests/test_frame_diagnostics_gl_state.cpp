// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_frame_diagnostics_gl_state.cpp
/// @brief FrameDiagnostics::savePng hands back the caller's pack alignment.
#include "gl_test_fixture.h"
#include "renderer/frame_diagnostics.h"
#include "test_helpers.h"

#include <glad/gl.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <string>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

class FrameDiagnosticsGlState : public GLTestFixture
{
protected:
    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        glPixelStorei(GL_PACK_ALIGNMENT, 4);  // GL's default, for the tests after this one
    }
};

} // namespace

// 3D_E-1288 C-506: the screenshot read set GL_PACK_ALIGNMENT to 1 and left it there.
TEST_F(FrameDiagnosticsGlState, SavePngRestoresPackAlignment)
{
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    const std::string path = (std::filesystem::temp_directory_path()
        / ("vestige_pack_align_" + Vestige::Testing::vestigeTestStamp() + ".png")).string();
    ASSERT_TRUE(FrameDiagnostics::savePng(path, 4, 4));
    std::filesystem::remove(path);

    GLint alignment = 0;
    glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
    EXPECT_EQ(alignment, 8) << "savePng left its own pack alignment behind";
}
