// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tree_shadow_parity.cpp
/// @brief Pins the copied screen-door dissolve between the tree's visible pass
///        and its shadow caster (3D_E-0685), and that both take their texture
///        derivatives before it (3D_E-1632).
///
/// There is no GLSL `#include`, so `tree_shadow.frag.glsl` carries its own
/// copy of `interleavedGradientNoise` and of the signed dissolve that uses it.
/// The copy exists so the ground shadow fades in lockstep with the drawn
/// canopy. If the two drift, nothing fails to build or link: the shadow just
/// dissolves on a different pattern from the tree above it. The GLSL text is
/// therefore the spec, as in test_grass_shadow_parity.cpp.

#include "shader_parity_helpers.h"

#include <gtest/gtest.h>

#include <regex>
#include <string>

namespace
{

using Vestige::Test::extractGlslFunction;
using Vestige::Test::readShaderFile;

/// Strip `//` comments and collapse whitespace, so a reworded comment or a
/// re-indent is not drift but a changed constant or operator is.
std::string normalise(const std::string& src)
{
    const std::string noComments = std::regex_replace(src, std::regex("//[^\\n]*"), "");
    return std::regex_replace(noComments, std::regex("\\s+"), " ");
}

/// The signed dissolve: from the `dither` declaration through the closing
/// brace of the `else` branch. Empty if the shape is not found.
std::string extractDissolve(const std::string& src)
{
    const size_t start = src.find("float dither = interleavedGradientNoise(");
    if (start == std::string::npos)
        return {};
    const size_t elsePos = src.find("else", start);
    if (elsePos == std::string::npos)
        return {};
    const size_t open = src.find('{', elsePos);
    if (open == std::string::npos)
        return {};
    int depth = 0;
    for (size_t i = open; i < src.size(); ++i)
    {
        if (src[i] == '{')
            ++depth;
        else if (src[i] == '}' && --depth == 0)
            return src.substr(start, i + 1 - start);
    }
    return {};
}

}  // namespace

TEST(TreeShadowParity, NoiseFunctionMatchesTheVisiblePass)
{
    const std::string mesh = readShaderFile("tree_mesh.frag.glsl");
    const std::string shadow = readShaderFile("tree_shadow.frag.glsl");
    ASSERT_FALSE(mesh.empty());
    ASSERT_FALSE(shadow.empty());

    const std::string meshFn = extractGlslFunction(mesh, "interleavedGradientNoise");
    const std::string shadowFn = extractGlslFunction(shadow, "interleavedGradientNoise");
    ASSERT_FALSE(meshFn.empty());
    EXPECT_EQ(normalise(shadowFn), normalise(meshFn))
        << "tree_shadow.frag.glsl's interleavedGradientNoise has drifted from "
           "tree_mesh.frag.glsl's, so tree shadows no longer dissolve with the canopy";
}

TEST(TreeShadowParity, DissolveMatchesTheVisiblePass)
{
    const std::string mesh = readShaderFile("tree_mesh.frag.glsl");
    const std::string shadow = readShaderFile("tree_shadow.frag.glsl");

    const std::string meshBlock = extractDissolve(mesh);
    const std::string shadowBlock = extractDissolve(shadow);
    ASSERT_FALSE(meshBlock.empty()) << "dissolve block not found in tree_mesh.frag.glsl";
    ASSERT_FALSE(shadowBlock.empty()) << "dissolve block not found in tree_shadow.frag.glsl";
    EXPECT_EQ(normalise(shadowBlock), normalise(meshBlock))
        << "the signed dissolve in tree_shadow.frag.glsl no longer matches "
           "tree_mesh.frag.glsl's";
}

// 3D_E-1287 (C-379): the visible pass scales leaf alpha up by mip level before
// its cutout, so distant canopies stay dense. The caster must apply the same
// rescale, or distant tree shadows come out thinner than the trees.
TEST(TreeShadowParity, AlphaMipRescaleMatchesTheVisiblePass)
{
    const std::string mesh = normalise(readShaderFile("tree_mesh.frag.glsl"));
    const std::string shadow = normalise(readShaderFile("tree_shadow.frag.glsl"));

    std::smatch rescale;
    const std::regex pattern("1\\.0 \\+ calcMipLevel\\(v_texCoord \\* texSize\\) \\* [0-9.]+");
    ASSERT_TRUE(std::regex_search(mesh, rescale, pattern))
        << "mip rescale not found in tree_mesh.frag.glsl";
    EXPECT_NE(shadow.find(rescale.str()), std::string::npos)
        << "tree_shadow.frag.glsl does not apply the visible pass's alpha rescale \""
        << rescale.str() << "\"";
}

// 3D_E-1632: a mip-mapped sample or a derivative compares a pixel with its
// neighbours, and is undefined once one of them has been discarded.
TEST(TreeShadowParity, NothingAfterTheFirstDiscardNeedsNeighbouringPixels)
{
    const std::regex needsNeighbours("\\b(texture|dFdx|dFdy|fwidth|calcMipLevel) ?\\(");
    for (const char* name : {"tree_mesh.frag.glsl", "tree_shadow.frag.glsl"})
    {
        const std::string src = readShaderFile(name);
        const std::string body = normalise(extractGlslFunction(src, "main"));
        const size_t firstDiscard = body.find("discard");
        ASSERT_NE(firstDiscard, std::string::npos) << name;
        ASSERT_TRUE(std::regex_search(body, needsNeighbours)) << name << ": nothing was tested";

        const std::string after = body.substr(firstDiscard);
        std::smatch found;
        EXPECT_FALSE(std::regex_search(after, found, needsNeighbours))
            << name << " calls " << found.str() << " after a discard";
    }

    // main() of the visible pass samples the shadow map after it discards.
    const std::string shadow =
        normalise(extractGlslFunction(readShaderFile("tree_mesh.frag.glsl"), "calcTreeShadow"));
    ASSERT_FALSE(shadow.empty());
    EXPECT_FALSE(std::regex_search(shadow, needsNeighbours));
}
