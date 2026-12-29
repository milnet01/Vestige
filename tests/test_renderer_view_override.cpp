// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_renderer_view_override.cpp
/// @brief A probe capture's view override reaches every draw path (3D_E-0735).
///
/// `Renderer::renderScene` takes a view override for probe captures and stores
/// the view it is using in `m_lastView`. Three of its draw paths, and
/// `drawMesh`, handed the shader the main camera's view instead. Most static
/// geometry and the sky were then drawn from the main camera on every cubemap
/// face, so every probe in the SH grid captured the same picture and the
/// "probe lighting" was one colour everywhere.
///
/// Most of those paths need a scene of their own to be drawn, so this reads the
/// source: every `u_view` uniform must be set from `m_lastView`. `m_lastView`
/// equals the camera's view whenever there is no override, so nothing
/// legitimate is ruled out. That the override decides what is drawn is tested
/// on a real frame, in test_renderer_frame_inputs.cpp.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{

/// The text between the first comma after `"u_view"` and the call's closing
/// parenthesis, read across lines and without whitespace.
std::string uViewArgument(const std::string& source, std::size_t at)
{
    std::size_t pos = source.find(',', at);
    if (pos == std::string::npos)
    {
        return {};
    }
    std::string arg;
    int depth = 0;
    for (++pos; pos < source.size(); ++pos)
    {
        const char c = source[pos];
        if (c == '(')
        {
            ++depth;
        }
        else if (c == ')')
        {
            if (depth == 0)
            {
                break;
            }
            --depth;
        }
        if (c != ' ' && c != '\n' && c != '\r' && c != '\t')
        {
            arg += c;
        }
    }
    return arg;
}

} // namespace

TEST(RendererViewOverride, NoDrawPathTakesItsViewFromTheCamera)
{
    const std::filesystem::path source =
        std::filesystem::path(VESTIGE_SHADER_DIR) / ".." / ".." / "engine" / "renderer" / "renderer.cpp";
    std::ifstream in(source);
    ASSERT_TRUE(in.good()) << "cannot open " << source;
    std::stringstream text;
    text << in.rdbuf();
    const std::string code = text.str();

    const std::string call = "setMat4(\"u_view\"";
    int uViewSets = 0;
    for (std::size_t at = code.find(call); at != std::string::npos; at = code.find(call, at + 1))
    {
        ++uViewSets;
        const auto lineNumber = std::count(code.begin(), code.begin() + static_cast<std::ptrdiff_t>(at), '\n') + 1;
        EXPECT_EQ(uViewArgument(code, at), "m_lastView")
            << "renderer.cpp:" << lineNumber << " sets u_view from something other than "
            << "m_lastView, which ignores a capture's view override";
    }
    // The anchor is real: if the uniform is renamed this test must not pass by finding nothing.
    EXPECT_GT(uViewSets, 0) << "no u_view uniform found in " << source;
}
