// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grass_shadow_parity.cpp
/// @brief Pins the one-generator contract behind GPU-grass shadow casting
///        (3D_E-0042): the shadow caster links the SAME `grass.vert.glsl` the
///        visible pass does, so a blade's shadow cannot drift from its
///        silhouette.
///
/// Why this needs a test at all: a mismatch here fails SILENTLY. If someone
/// renames a varying in `grass.vert.glsl`, the visible program still links
/// (its own fragment shader is edited alongside) while the shadow program
/// fails to link at runtime — `GrassRenderer::init` logs a warning, the field
/// keeps drawing, and the shadows simply stop existing. No build error, no
/// test failure, no crash. For the names, the GLSL text is therefore the spec,
/// as in the Sh2/Sh3 cloth parity tests. What the caster writes is read back
/// from the shader itself.

#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <cmath>
#include <regex>
#include <string>

namespace
{

using Vestige::Test::readShaderFile;

/// Does @p src declare `<qualifier> <type> <name>;` at top level?
bool declaresVarying(const std::string& src,
                     const std::string& qualifier,
                     const std::string& type,
                     const std::string& name)
{
    const std::regex re("(^|\\n)\\s*" + qualifier + "\\s+" + type + "\\s+" + name + "\\s*;");
    return std::regex_search(src, re);
}

// The varyings grass_shadow.frag.glsl consumes. Every one must be produced by
// grass.vert.glsl or the shadow program will not link.
constexpr const char* kCasterInputs[] = {"v_normal", "v_tint"};

}  // namespace

// Every `in` the caster's fragment stage declares is an `out` of the shared
// vertex shader. This is the assertion that goes red on a renamed varying.
TEST(GrassShadowParity, CasterInputsAreProducedByTheSharedVertexShader)
{
    const std::string vert = readShaderFile("grass.vert.glsl");
    const std::string frag = readShaderFile("grass_shadow.frag.glsl");
    ASSERT_FALSE(vert.empty());
    ASSERT_FALSE(frag.empty());

    for (const char* name : kCasterInputs)
    {
        EXPECT_TRUE(declaresVarying(frag, "in", "vec3", name))
            << "grass_shadow.frag.glsl no longer reads " << name
            << " — update kCasterInputs if that is deliberate";
        EXPECT_TRUE(declaresVarying(vert, "out", "vec3", name))
            << "grass.vert.glsl no longer writes " << name
            << ", so the grass shadow program will fail to link at runtime and "
               "the field will silently stop casting shadows (3D_E-0042)";
    }
}

// The caster writes the RSM flux attachment the directional shadow map's MRT
// expects (the shadow_depth.frag contract, Phase 13 G1) — a caster that writes
// depth but no flux leaves a hole in the world-space GI inject pass.
class GrassShadowCasterTest : public Vestige::Test::GLTestFixture {};

TEST_F(GrassShadowCasterTest, CasterWritesTheRsmFluxAttachment)
{
    using namespace Vestige::Test;
    ShaderProgram caster(withInputAsUniform(
        withInputAsUniform(readShaderFile("grass_shadow.frag.glsl"), "vec3", "v_normal"),
        "vec3", "v_tint"));
    ASSERT_TRUE(caster.valid());

    const glm::vec3 tint(0.2f, 0.5f, 0.1f);
    const glm::vec3 radiance(3.0f, 2.0f, 1.0f);
    // The light falls straight down on a blade whose normal leans 60 degrees: half of it.
    const glm::vec4 flux = caster.run({
        {"v_normal", glm::vec3(std::sqrt(3.0f), 1.0f, 0.0f)},
        {"v_tint", tint},
        {"u_lightRadiance", radiance},
        {"u_lightDir", glm::vec3(0.0f, -2.0f, 0.0f)},
    });
    const glm::vec3 expected = tint * radiance * 0.5f;
    EXPECT_NEAR(flux.r, expected.r, 1e-5f);
    EXPECT_NEAR(flux.g, expected.g, 1e-5f);
    EXPECT_NEAR(flux.b, expected.b, 1e-5f);
    EXPECT_EQ(flux.a, 1.0f) << "the flux is not marked as covered";
}

// Grass blades are real opaque geometry, not alpha-cut cards. The absence of
// `discard` is what keeps early-Z alive through the shadow pass and makes this
// feature affordable at all (docs/research/grass_shadows_research.md §2.2) —
// so a `discard` appearing here is a performance regression worth failing on.
TEST(GrassShadowParity, CasterDoesNotDiscard)
{
    const std::string frag = readShaderFile("grass_shadow.frag.glsl");
    ASSERT_FALSE(frag.empty());

    // Match the statement, not the word — the file's comments discuss `discard`.
    const std::regex discardStmt("(^|\\n)\\s*[^/\\n]*\\bdiscard\\s*;");
    EXPECT_FALSE(std::regex_search(frag, discardStmt))
        << "a discard in the grass shadow caster disables early-Z for the whole "
           "shadow pass; grass blades are opaque geometry with nothing to cut out";
}
