// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_formula_glsl_snippet.cpp
/// @brief 3D_E-0874 — the Workbench's "Copy as GLSL" text compiles on its own.
///
/// A division is emitted as safeDiv(), which the copied text did not
/// define, so any formula with a '/' failed to compile when pasted.
///
/// Needs a GL context: the test compiles the snippet in a shader.

#include "gl_test_fixture.h"
#include "formula/codegen_glsl.h"
#include "formula/expression.h"
#include "formula/expression_eval.h"
#include "formula/formula.h"
#include "formula/physics_templates.h"
#include "formula/safe_math.h"
#include "shader_parity_helpers.h"

#include <gtest/gtest.h>
#include <glad/gl.h>

#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Vestige::FormulaGlslSnippet::Test
{

class FormulaGlslSnippetTest : public ::Vestige::Test::GLTestFixture
{
};

/// Compiles `source` as a fragment shader; returns the log, empty on success.
std::string compileLog(const std::string& source)
{
    const GLuint shader = glCreateShader(GL_FRAGMENT_SHADER);
    const char* text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    std::string log;
    if (ok != GL_TRUE)
    {
        char buffer[1024] = {};
        glGetShaderInfoLog(shader, sizeof(buffer), nullptr, buffer);
        log = buffer[0] != '\0' ? buffer : "compile failed with no log";
    }
    glDeleteShader(shader);
    return log;
}

FormulaDefinition ratioFormula()
{
    FormulaDefinition formula;
    formula.name = "scaled_ratio";
    formula.description = "k * a / b";
    formula.inputs.push_back({"a", FormulaValueType::FLOAT, "", 0.0f});
    formula.inputs.push_back({"b", FormulaValueType::FLOAT, "", 0.0f});
    formula.expressions[QualityTier::FULL] = ExprNode::binaryOp(
        "/",
        ExprNode::binaryOp("*", ExprNode::variable("k"), ExprNode::variable("a")),
        ExprNode::variable("b"));
    return formula;
}

const char* const kMain =
    "out vec4 colour;\n"
    "void main() { colour = vec4(scaledRatio(1.0, 2.0)); }\n";

TEST_F(FormulaGlslSnippetTest, SnippetWithDivisionCompilesWhenPasted_0874)
{
    const FormulaDefinition formula = ratioFormula();
    const std::string snippet = CodegenGlsl::generateSnippet(formula, {{"k", 3.0f}});
    ASSERT_NE(snippet.find("safeDiv("), std::string::npos)
        << "the formula no longer emits safeDiv; pick one that does";

    EXPECT_EQ(compileLog("#version 450 core\n" + snippet + kMain), "");
}

// GLSL's pow() is undefined for a negative base; the evaluator the formula
// was fitted with is not, so the shader must give the evaluator's answer.
TEST_F(FormulaGlslSnippetTest, PowerOfANegativeNumberMatchesTheEvaluator_1447)
{
    ::Vestige::Test::ShaderProgram program(
        "#version 450 core\n" + std::string(SafeMath::glslPrelude())
        + "uniform float u_base;\nuniform float u_exp;\nout vec4 outColor;\n"
          "void main() { outColor = vec4(safePow(u_base, u_exp)); }\n");
    ASSERT_TRUE(program.valid());

    for (const float base : {-2.0f, -1.5f, -1.0f, -0.5f, 0.0f, 0.5f, 2.0f})
    {
        for (const float exponent : {-3.0f, -2.0f, -1.0f, 0.0f, 0.5f, 1.0f, 2.0f, 3.0f, 5.0f})
        {
            if (base == 0.0f && exponent < 0.0f)
            {
                continue;  // infinite in C++, undefined in GLSL
            }
            const float expected = SafeMath::safePow(base, exponent);
            const float actual = program.run({{"u_base", base}, {"u_exp", exponent}}).x;
            EXPECT_NEAR(actual, expected, 1e-4f * (1.0f + std::fabs(expected)))
                << "base " << base << ", exponent " << exponent;
        }
    }
}

/// A formula of the inputs a and b, called "sampled_value".
FormulaDefinition sampleFormula(std::unique_ptr<ExprNode> expression)
{
    FormulaDefinition formula;
    formula.name = "sampled_value";
    formula.inputs.push_back({"a", FormulaValueType::FLOAT, "", 0.0f});
    formula.inputs.push_back({"b", FormulaValueType::FLOAT, "", 0.0f});
    formula.expressions[QualityTier::FULL] = std::move(expression);
    return formula;
}

/// Exports sampleFormula() and draws its result into one pixel.
std::string samplePixel(const FormulaDefinition& formula,
                        const std::map<std::string, float>& coefficients)
{
    return "#version 450 core\n" + CodegenGlsl::generateSnippet(formula, coefficients)
        + "uniform float u_a;\nuniform float u_b;\nout vec4 outColor;\n"
          "void main() { outColor = vec4(sampledValue(u_a, u_b)); }\n";
}

TEST_F(FormulaGlslSnippetTest, ModMatchesTheEvaluator_1117)
{
    const FormulaDefinition formula = sampleFormula(
        ExprNode::binaryOp("mod", ExprNode::variable("a"), ExprNode::variable("b")));
    ::Vestige::Test::ShaderProgram program(samplePixel(formula, {}));
    ASSERT_TRUE(program.valid());

    // Whole multiples only of numbers a float holds exactly: at 0.6 mod 0.2,
    // say, a rounding either way lands on 0 or just under 0.2.
    const ExpressionEvaluator evaluator;
    for (const float b : {-3.0f, -0.7f, 0.0f, 0.7f, 2.0f, 3.0f, 360.0f})
    {
        for (const float a : {-725.5f, -7.3f, -6.0f, -1.0f, -0.25f, 0.0f, 0.25f, 1.0f, 6.0f, 725.5f})
        {
            const float expected =
                evaluator.evaluate(*formula.getExpression(), {{"a", a}, {"b", b}});
            const float actual = program.run({{"u_a", a}, {"u_b", b}}).x;
            EXPECT_NEAR(actual, expected, 2e-4f) << a << " mod " << b;
        }
    }
}

/// Draws the formula's exported function at each point and compares the pixel
/// with the evaluator's answer.
void expectShaderMatchesEvaluator(const FormulaDefinition& formula,
                                  const std::vector<ExpressionEvaluator::VariableMap>& points)
{
    std::string source = "#version 450 core\n"
        + CodegenGlsl::generateSnippet(formula, formula.coefficients) + "out vec4 outColor;\n";
    std::string arguments;
    for (const auto& input : formula.inputs)
    {
        source += "uniform float u_" + input.name + ";\n";
        arguments += (arguments.empty() ? "u_" : ", u_") + input.name;
    }
    source += "void main() { outColor = vec4(" + CodegenGlsl::toGlslFunctionName(formula.name)
        + "(" + arguments + ")); }\n";
    ::Vestige::Test::ShaderProgram program(source);
    ASSERT_TRUE(program.valid()) << source;

    const std::unordered_map<std::string, float> coefficients(
        formula.coefficients.begin(), formula.coefficients.end());
    const ExpressionEvaluator evaluator;
    for (const auto& point : points)
    {
        ::Vestige::Test::UniformTable uniforms;
        for (const auto& [name, value] : point)
        {
            uniforms["u_" + name] = value;
        }
        const float expected = evaluator.evaluate(*formula.getExpression(), point, coefficients);
        EXPECT_NEAR(program.run(uniforms).x, expected, 1e-4f * (1.0f + std::fabs(expected)))
            << formula.name;
    }
}

TEST_F(FormulaGlslSnippetTest, BuiltInFormulasMatchTheEvaluator)
{
    expectShaderMatchesEvaluator(PhysicsTemplates::createAerodynamicDrag(),
        {{{"vDotN", 5.0f}, {"surfaceArea", 2.0f}, {"airDensity", 1.225f}},
         {{"vDotN", -3.0f}, {"surfaceArea", 0.5f}, {"airDensity", 1.0f}}});
    expectShaderMatchesEvaluator(PhysicsTemplates::createFresnelSchlick(),
        {{{"cosTheta", 0.0f}}, {{"cosTheta", 0.5f}}, {{"cosTheta", 1.0f}}});
    expectShaderMatchesEvaluator(PhysicsTemplates::createBeerLambert(),
        {{{"I0", 1.0f}, {"depth", 0.0f}}, {{"I0", 2.0f}, {"depth", 2.0f}}});
}

TEST_F(FormulaGlslSnippetTest, NegatedNegativeConstantCompiles_1118)
{
    // -(-0.5) * a + -(k) * b, with k fitted to -0.25
    const FormulaDefinition formula = sampleFormula(ExprNode::binaryOp(
        "+",
        ExprNode::binaryOp("*", ExprNode::unaryOp("negate", ExprNode::literal(-0.5f)),
                           ExprNode::variable("a")),
        ExprNode::binaryOp("*", ExprNode::unaryOp("negate", ExprNode::variable("k")),
                           ExprNode::variable("b"))));
    ::Vestige::Test::ShaderProgram program(samplePixel(formula, {{"k", -0.25f}}));
    ASSERT_TRUE(program.valid());
    EXPECT_NEAR(program.run({{"u_a", 2.0f}, {"u_b", 8.0f}}).x, 3.0f, 1e-5f);
}

TEST_F(FormulaGlslSnippetTest, TwoPastedSnippetsCompileTogether_0874)
{
    const FormulaDefinition formula = ratioFormula();
    FormulaDefinition other = ratioFormula();
    other.name = "other_ratio";
    const std::string both = CodegenGlsl::generateSnippet(formula, {{"k", 3.0f}})
                           + CodegenGlsl::generateSnippet(other, {{"k", 4.0f}});

    EXPECT_EQ(compileLog("#version 450 core\n" + both + kMain), "");
}

TEST(FormulaGlslSnippet, FormulaWithoutExpressionGivesNothing_0874)
{
    FormulaDefinition formula;
    formula.name = "empty";
    EXPECT_EQ(CodegenGlsl::generateSnippet(formula, {}), "");
}

}  // namespace Vestige::FormulaGlslSnippet::Test
