// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_formula_compiler.cpp
/// @brief Unit tests for the Formula Pipeline FP-3: C++/GLSL code generators,
///        LUT generator, and LUT loader.
#include "formula/codegen_cpp.h"
#include "formula/codegen_glsl.h"
#include "formula/expression.h"
#include "formula/expression_eval.h"
#include "formula/formula.h"
#include "formula/formula_library.h"
#include "formula/lut_generator.h"
#include "formula/lut_loader.h"
#include "formula/node_graph.h"
#include "formula/physics_templates.h"
#include "formula/safe_math.h"
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>

using namespace Vestige;

// ===========================================================================
// CodegenCpp — Name conversion
// ===========================================================================

TEST(CodegenCpp, SnakeToCamelCase)
{
    EXPECT_EQ(CodegenCpp::toCppFunctionName("aerodynamic_drag"), "aerodynamicDrag");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("fresnel_schlick"), "fresnelSchlick");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("beer_lambert"), "beerLambert");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("polynomial_distance_falloff"), "polynomialDistanceFalloff");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("simple"), "simple");
}

// ===========================================================================
// CodegenCpp — Type conversions
// ===========================================================================

TEST(CodegenCpp, TypeConversion)
{
    EXPECT_EQ(CodegenCpp::toCppType(FormulaValueType::FLOAT), "float");
    EXPECT_EQ(CodegenCpp::toCppType(FormulaValueType::VEC3), "glm::vec3");
    EXPECT_EQ(CodegenCpp::toCppParamType(FormulaValueType::FLOAT), "float");
    EXPECT_EQ(CodegenCpp::toCppParamType(FormulaValueType::VEC3), "const glm::vec3&");
}

// ===========================================================================
// CodegenCpp — Float literal formatting
// ===========================================================================

TEST(CodegenCpp, FloatLiterals)
{
    // Integer-valued floats get decimal point
    std::string lit1 = CodegenCpp::floatLiteral(1.0f);
    EXPECT_NE(lit1.find('.'), std::string::npos);
    EXPECT_NE(lit1.find('f'), std::string::npos);

    // Small values use scientific notation
    std::string litSmall = CodegenCpp::floatLiteral(1.81e-5f);
    EXPECT_NE(litSmall.find('e'), std::string::npos);
    EXPECT_NE(litSmall.find('f'), std::string::npos);

    // Zero
    std::string litZero = CodegenCpp::floatLiteral(0.0f);
    EXPECT_NE(litZero.find('f'), std::string::npos);
}

// 3D_E-0874: a generated literal must read back as the float it was written
// from, or exported code computes with a different coefficient than the fit.
TEST(CodegenCpp, FloatLiteralsRoundTrip)
{
    // A fixed sweep across every finite positive float, both signs.
    for (uint32_t bits = 1; bits < 0x7F800000u; bits += 104729u)
    {
        float positive = 0.0f;
        std::memcpy(&positive, &bits, sizeof(positive));
        for (const float val : {positive, -positive})
        {
            const std::string cpp = CodegenCpp::floatLiteral(val);
            ASSERT_FALSE(cpp.empty());
            ASSERT_EQ(cpp.back(), 'f') << cpp;
            ASSERT_EQ(std::strtof(cpp.substr(0, cpp.size() - 1).c_str(), nullptr), val)
                << "C++ literal " << cpp << " for bits 0x" << std::hex << bits;

            const std::string glsl = CodegenGlsl::floatLiteral(val);
            ASSERT_EQ(std::strtof(glsl.c_str(), nullptr), val)
                << "GLSL literal " << glsl << " for bits 0x" << std::hex << bits;
        }
    }
}

// ===========================================================================
// CodegenCpp — Expression emission
// ===========================================================================

TEST(CodegenCpp, EmitLiteral)
{
    auto node = ExprNode::literal(3.14f);
    std::string code = CodegenCpp::emitExpression(*node, {});
    EXPECT_NE(code.find("3.14"), std::string::npos);
    EXPECT_NE(code.find('f'), std::string::npos);
}

TEST(CodegenCpp, EmitVariable)
{
    auto node = ExprNode::variable("windSpeed");
    std::string code = CodegenCpp::emitExpression(*node, {});
    EXPECT_EQ(code, "windSpeed");
}

TEST(CodegenCpp, EmitCoefficientInlined)
{
    auto node = ExprNode::variable("Cd");
    std::map<std::string, float> coeffs = {{"Cd", 0.47f}};
    std::string code = CodegenCpp::emitExpression(*node, coeffs);
    // Should inline the coefficient value, not the variable name
    EXPECT_EQ(code.find("Cd"), std::string::npos);
    EXPECT_NE(code.find("0.47"), std::string::npos);
}

TEST(CodegenCpp, EmitBinaryOps)
{
    auto add = ExprNode::binaryOp("+", ExprNode::variable("a"), ExprNode::variable("b"));
    EXPECT_NE(CodegenCpp::emitExpression(*add, {}).find("+"), std::string::npos);

    auto mul = ExprNode::binaryOp("*", ExprNode::literal(2.0f), ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*mul, {}).find("*"), std::string::npos);

    // AUDIT M11: pow emits through SafeMath::safePow, not bare std::pow.
    auto pw = ExprNode::binaryOp("pow", ExprNode::variable("x"), ExprNode::literal(2.0f));
    EXPECT_NE(CodegenCpp::emitExpression(*pw, {}).find("SafeMath::safePow"),
              std::string::npos);

    auto mn = ExprNode::binaryOp("min", ExprNode::variable("a"), ExprNode::variable("b"));
    EXPECT_NE(CodegenCpp::emitExpression(*mn, {}).find("std::min"), std::string::npos);
}

TEST(CodegenCpp, EmitUnaryOps)
{
    auto s = ExprNode::unaryOp("sin", ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*s, {}).find("std::sin"), std::string::npos);

    auto neg = ExprNode::unaryOp("negate", ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*neg, {}).find("-"), std::string::npos);

    auto sat = ExprNode::unaryOp("saturate", ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*sat, {}).find("std::clamp"), std::string::npos);
}

// The ternary form wrote its argument twice, so each nested sign doubled the
// generated code (3D_E-0874).
TEST(CodegenCpp, SignEmitsItsArgumentOnce)
{
    auto nested = ExprNode::unaryOp("sign",
        ExprNode::unaryOp("sign", ExprNode::unaryOp("sin", ExprNode::variable("x"))));
    const std::string code = CodegenCpp::emitExpression(*nested, {});

    size_t count = 0;
    for (size_t at = code.find("std::sin"); at != std::string::npos;
         at = code.find("std::sin", at + 1))
    {
        ++count;
    }
    EXPECT_EQ(count, 1u) << code;
}

TEST(CodegenCpp, EmitConditional)
{
    auto cond = ExprNode::conditional(
        ExprNode::variable("flag"),
        ExprNode::literal(1.0f),
        ExprNode::literal(0.0f));
    std::string code = CodegenCpp::emitExpression(*cond, {});
    EXPECT_NE(code.find("flag"), std::string::npos);
    EXPECT_NE(code.find("?"), std::string::npos);
}

// ===========================================================================
// CodegenCpp — Full function generation
// ===========================================================================

TEST(CodegenCpp, GenerateAerodynamicDrag)
{
    auto formula = PhysicsTemplates::createAerodynamicDrag();
    std::string code = CodegenCpp::generateFunction(formula);

    EXPECT_NE(code.find("aerodynamicDrag"), std::string::npos);
    EXPECT_NE(code.find("inline"), std::string::npos);
    EXPECT_NE(code.find("float"), std::string::npos);
    EXPECT_NE(code.find("vDotN"), std::string::npos);
    EXPECT_NE(code.find("surfaceArea"), std::string::npos);
    EXPECT_NE(code.find("return"), std::string::npos);
    // Coefficient Cd=0.47 should be inlined
    EXPECT_NE(code.find("0.47"), std::string::npos);
    // Variable name "Cd" should NOT appear as parameter
    EXPECT_EQ(code.find("float Cd"), std::string::npos);
}

TEST(CodegenCpp, GenerateHeader)
{
    auto templates = PhysicsTemplates::createAll();
    std::vector<const FormulaDefinition*> ptrs;
    for (const auto& t : templates)
        ptrs.push_back(&t);

    std::string header = CodegenCpp::generateHeader(ptrs);

    EXPECT_NE(header.find("#pragma once"), std::string::npos);
    EXPECT_NE(header.find("namespace Vestige::Formulas"), std::string::npos);
    EXPECT_NE(header.find("aerodynamicDrag"), std::string::npos);
    EXPECT_NE(header.find("fresnelSchlick"), std::string::npos);
    EXPECT_NE(header.find("beerLambert"), std::string::npos);
    EXPECT_NE(header.find("hookeSpring"), std::string::npos);
}

// The generator writes an infinite or NaN literal as std::numeric_limits, so
// the header it emits has to include <limits> itself (3D_E-0874).
TEST(CodegenCpp, HeaderIncludesLimitsForTheNonFiniteLiteralsItEmits)
{
    FormulaDefinition formula;
    formula.name = "upper_bound";
    formula.expressions[QualityTier::FULL] =
        ExprNode::literal(std::numeric_limits<float>::infinity());

    std::string header = CodegenCpp::generateHeader({&formula});

    ASSERT_NE(header.find("std::numeric_limits"), std::string::npos);
    EXPECT_NE(header.find("#include <limits>"), std::string::npos);
}

// ===========================================================================
// CodegenGlsl — Expression emission
// ===========================================================================

TEST(CodegenGlsl, EmitVariable)
{
    auto node = ExprNode::variable("windSpeed");
    std::string code = CodegenGlsl::emitExpression(*node, {});
    EXPECT_EQ(code, "windSpeed");
}

TEST(CodegenGlsl, NoStdPrefix)
{
    auto s = ExprNode::unaryOp("sin", ExprNode::variable("x"));
    std::string code = CodegenGlsl::emitExpression(*s, {});
    // GLSL: sin(x), not std::sin(x)
    EXPECT_NE(code.find("sin("), std::string::npos);
    EXPECT_EQ(code.find("std::"), std::string::npos);
}

TEST(CodegenGlsl, NoFSuffix)
{
    auto node = ExprNode::literal(3.14f);
    std::string code = CodegenGlsl::emitExpression(*node, {});
    EXPECT_NE(code.find("3.14"), std::string::npos);
    // GLSL float literals don't have 'f' suffix
    EXPECT_EQ(code.find('f'), std::string::npos);
}

TEST(CodegenGlsl, GlslTypes)
{
    EXPECT_EQ(CodegenGlsl::toGlslType(FormulaValueType::FLOAT), "float");
    EXPECT_EQ(CodegenGlsl::toGlslType(FormulaValueType::VEC3), "vec3");
}

TEST(CodegenGlsl, GenerateFunction)
{
    auto formula = PhysicsTemplates::createFresnelSchlick();
    std::string code = CodegenGlsl::generateFunction(formula);

    EXPECT_NE(code.find("fresnelSchlick"), std::string::npos);
    EXPECT_NE(code.find("float"), std::string::npos);
    EXPECT_NE(code.find("cosTheta"), std::string::npos);
    EXPECT_NE(code.find("return"), std::string::npos);
    // AUDIT M11: pow is emitted as safePow so the prelude-provided guard is used.
    EXPECT_NE(code.find("safePow("), std::string::npos);
    // 3D_E-0012: provenance comment carries the formula name, source, and R².
    EXPECT_NE(code.find("fresnel_schlick"), std::string::npos);
    EXPECT_NE(code.find("source:"), std::string::npos);
    EXPECT_NE(code.find("R²:"), std::string::npos);
    // Should NOT have C++ artifacts
    EXPECT_EQ(code.find("std::"), std::string::npos);
    EXPECT_EQ(code.find("inline"), std::string::npos);
    EXPECT_EQ(code.find("glm::"), std::string::npos);
}

// 3D_E-0874: a node with too few children made the generators write "0.0"
// in its place, where the evaluator throws: a broken formula exported as
// code that compiles and quietly returns the wrong number.
TEST(CodegenBoth, ANodeMissingAChildThrowsAsTheEvaluatorDoes)
{
    auto binary = ExprNode::binaryOp("+", ExprNode::variable("a"), ExprNode::variable("b"));
    binary->children.pop_back();
    auto unary = ExprNode::unaryOp("sin", ExprNode::variable("a"));
    unary->children.clear();
    auto conditional = ExprNode::conditional(ExprNode::variable("a"), ExprNode::variable("b"),
                                             ExprNode::variable("c"));
    conditional->children.pop_back();

    for (const ExprNode* node : {binary.get(), unary.get(), conditional.get()})
    {
        EXPECT_THROW(CodegenCpp::emitExpression(*node, {}), std::runtime_error);
        EXPECT_THROW(CodegenGlsl::emitExpression(*node, {}), std::runtime_error);
    }
}

// Not run red: before the fix a null child was dereferenced, which is a
// crash and not a failing assertion.
TEST(CodegenBoth, ANullChildThrowsAsTheEvaluatorDoes)
{
    auto binary = ExprNode::binaryOp("+", ExprNode::variable("a"), ExprNode::variable("b"));
    binary->children[1].reset();
    EXPECT_THROW(CodegenCpp::emitExpression(*binary, {}), std::runtime_error);
    EXPECT_THROW(CodegenGlsl::emitExpression(*binary, {}), std::runtime_error);
}

// 3D_E-0874: a variable that is neither an input nor a coefficient was
// written as a bare name, so the generated header failed to compile far from
// the formula that caused it. The evaluator throws "Undefined variable".
TEST(CodegenCpp, FunctionUsingAnUndefinedVariableThrows)
{
    auto formula = PhysicsTemplates::createFresnelSchlick();
    ASSERT_NO_THROW(CodegenCpp::generateFunction(formula));

    formula.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("cosTheta"), ExprNode::variable("typo"));
    EXPECT_THROW(CodegenCpp::generateFunction(formula), std::runtime_error);
}

// 3D_E-1280: the GLSL generator wrote the unknown name bare, where a shader
// can bind it to an unrelated uniform or global.
TEST(CodegenGlsl, FunctionUsingAnUndefinedVariableThrows_1280)
{
    auto formula = PhysicsTemplates::createFresnelSchlick();
    ASSERT_NO_THROW(CodegenGlsl::generateFunction(formula));

    formula.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("cosTheta"), ExprNode::variable("typo"));
    EXPECT_THROW(CodegenGlsl::generateFunction(formula), std::runtime_error);
}

// 3D_E-0813: roughness and F0 are inputs, so the exports take them as
// parameters, and the metallic Fresnel takes and returns a vec3.
TEST(CodegenGlsl, SpecularLobeExportsTakeRoughnessAndF0)
{
    EXPECT_NE(CodegenGlsl::generateFunction(PhysicsTemplates::createGgxDistributionParam())
                  .find("float ggxDistributionParam(float NdotH, float alpha)"),
              std::string::npos);
    EXPECT_NE(CodegenGlsl::generateFunction(PhysicsTemplates::createSmithGgxVisibility())
                  .find("float smithGgxVisibility(float NdotV, float NdotL, float alpha)"),
              std::string::npos);
    EXPECT_NE(CodegenGlsl::generateFunction(PhysicsTemplates::createFresnelSchlickF0())
                  .find("float fresnelSchlickF0(float cosTheta, float f0)"),
              std::string::npos);
    const std::string metallic =
        CodegenGlsl::generateFunction(PhysicsTemplates::createFresnelSchlickMetallic());
    EXPECT_NE(metallic.find("vec3 fresnelSchlickMetallic(float cosTheta, vec3 f0)"),
              std::string::npos) << metallic;
    EXPECT_NE(CodegenCpp::generateFunction(PhysicsTemplates::createFresnelSchlickMetallic())
                  .find("glm::vec3 fresnelSchlickMetallic(float cosTheta, const glm::vec3& f0)"),
              std::string::npos);
}

TEST(CodegenGlsl, ProvenanceCommentSanitisesNewlines)
{
    // 3D_E-0012 / AUDIT §H11 comment-injection sibling: a newline in a
    // free-text field must not break out of the `//` comment into emitted
    // GLSL. The emitter collapses CR/LF to spaces.
    FormulaDefinition f;
    f.name = "inj_test";
    f.description = "line one\nfloat evil() { return 0.0; }";
    f.source = "src\r\nmore";
    f.inputs = {{"x", FormulaValueType::FLOAT, "", 0.0f}};
    f.output = {FormulaValueType::FLOAT, ""};
    f.expressions[QualityTier::FULL] = ExprNode::variable("x");

    const std::string code = CodegenGlsl::generateFunction(f);
    // The injected function signature must not appear on its own comment-free
    // line: no raw newline survives inside the description/source comments.
    EXPECT_EQ(code.find("\nfloat evil"), std::string::npos);
    EXPECT_EQ(code.find("src\r"), std::string::npos);
}

// A comment line that ends in a backslash joins the next line to the comment
// (C++ and GLSL both), which would swallow the function's signature. Trailing
// spaces after the backslash do not stop GCC joining them (3D_E-0874).
TEST(CodegenBoth, ACommentCannotSwallowTheNextLine)
{
    for (const char* description : {"ends in a backslash\\", "then a space\\ "})
    {
        FormulaDefinition f;
        f.name = "splice_test";
        f.description = description;
        f.inputs = {{"x", FormulaValueType::FLOAT, "", 0.0f}};
        f.output = {FormulaValueType::FLOAT, ""};
        f.expressions[QualityTier::FULL] = ExprNode::variable("x");

        for (const std::string& code : {CodegenCpp::generateFunction(f),
                                        CodegenGlsl::generateFunction(f)})
        {
            EXPECT_EQ(code.find("\\\n"), std::string::npos) << code;
            EXPECT_EQ(code.find("\\ \n"), std::string::npos) << code;
        }
    }
}

// Underscores are dropped from a function name, but the validators allow a
// leading one: "_1foo" became "1foo" and "_" became "", neither a legal
// identifier. One leading underscore is kept (3D_E-0874).
TEST(CodegenBoth, FunctionNameKeepsOneLeadingUnderscore)
{
    EXPECT_EQ(CodegenCpp::toCppFunctionName("_1foo"), "_1foo");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("_"), "_");
    EXPECT_EQ(CodegenCpp::toCppFunctionName("_wind_speed"), "_windSpeed");
    EXPECT_EQ(CodegenGlsl::toGlslFunctionName("_1foo"), "_1foo");
    EXPECT_EQ(CodegenGlsl::toGlslFunctionName("_"), "_");
    EXPECT_EQ(CodegenGlsl::toGlslFunctionName("_wind_speed"), "_windSpeed");
}

TEST(CodegenGlsl, GenerateFileEmitsBanner)
{
    // 3D_E-0012: the --export-glsl verb passes a provenance banner (tool
    // version + library hash) the engine codegen can't compute itself.
    auto templates = PhysicsTemplates::createAll();
    std::vector<const FormulaDefinition*> ptrs;
    for (const auto& t : templates) ptrs.push_back(&t);

    const std::string banner = "// Generated by Vestige Formula Workbench v9.9.9\n"
                               "// library hash: deadbeefdeadbeef\n";
    const std::string file =
        CodegenGlsl::generateFile(ptrs, QualityTier::FULL, banner);

    EXPECT_NE(file.find("Workbench v9.9.9"), std::string::npos);
    EXPECT_NE(file.find("library hash: deadbeefdeadbeef"), std::string::npos);
    // Banner sits before the prelude / functions.
    EXPECT_LT(file.find("library hash:"), file.find("float safeDiv("));
    // Default (no banner) omits it — back-compat.
    EXPECT_EQ(CodegenGlsl::generateFile(ptrs).find("library hash:"),
              std::string::npos);
}

TEST(CodegenGlsl, GenerateFile)
{
    auto templates = PhysicsTemplates::createAll();
    std::vector<const FormulaDefinition*> ptrs;
    for (const auto& t : templates)
        ptrs.push_back(&t);

    std::string file = CodegenGlsl::generateFile(ptrs);

    EXPECT_NE(file.find("DO NOT EDIT"), std::string::npos);
    EXPECT_NE(file.find("aerodynamicDrag"), std::string::npos);
    EXPECT_NE(file.find("fresnelSchlick"), std::string::npos);
    // AUDIT H12 / M11: prelude must be emitted before functions.
    EXPECT_NE(file.find("safeDiv"), std::string::npos);
    EXPECT_NE(file.find("safeSqrt"), std::string::npos);
    EXPECT_NE(file.find("safeLog"), std::string::npos);
    EXPECT_NE(file.find("safePow"), std::string::npos);
}

namespace
{
// Minimal GLSL-preprocessor stand-in: honours #ifndef / #define / #endif,
// the only directives generateFile emits, and drops lines inside a skipped
// block. Enough to see what a shader including two generated files keeps.
std::string preprocessGuards(const std::string& src)
{
    std::istringstream in(src);
    std::set<std::string> defined;
    std::vector<bool> active{true};
    std::string line;
    std::string out;
    while (std::getline(in, line))
    {
        std::istringstream words(line);
        std::string directive;
        std::string name;
        words >> directive >> name;
        if (directive == "#ifndef")
        {
            active.push_back(active.back() && defined.count(name) == 0);
        }
        else if (directive == "#endif")
        {
            active.pop_back();
        }
        else if (active.back())
        {
            if (directive == "#define")
                defined.insert(name);
            else
                out += line + "\n";
        }
    }
    return out;
}

size_t countOccurrences(const std::string& haystack, const std::string& needle)
{
    size_t n = 0;
    for (size_t pos = haystack.find(needle); pos != std::string::npos;
         pos = haystack.find(needle, pos + needle.size()))
        ++n;
    return n;
}
} // namespace

namespace
{
/// A formula of this name that returns its one input.
FormulaDefinition identityFormula(const std::string& name)
{
    FormulaDefinition formula;
    formula.name = name;
    formula.inputs = {{"x", FormulaValueType::FLOAT, "", 0.0f}};
    formula.expressions[QualityTier::FULL] = ExprNode::variable("x");
    return formula;
}
} // namespace

// 3D_E-1280: both names become fooBar, so the second function sat behind the
// first one's guard and was missing from the shader without an error.
TEST(CodegenGlsl, TwoFormulasWithOneFunctionNameThrow_1280)
{
    const FormulaDefinition snake = identityFormula("foo_bar");
    const FormulaDefinition camel = identityFormula("fooBar");
    EXPECT_NO_THROW(CodegenGlsl::generateFile({&snake}));
    EXPECT_THROW(CodegenGlsl::generateFile({&snake, &camel}), std::runtime_error);
}

TEST(CodegenGlsl, ALeadingUnderscoreMakesNoReservedGuard_1280)
{
    const FormulaDefinition plain = identityFormula("foo");
    const FormulaDefinition leading = identityFormula("_foo");
    const std::string file = CodegenGlsl::generateFile({&plain, &leading});
    EXPECT_EQ(file.find("__"), std::string::npos) << file;

    const std::string seen = preprocessGuards(file);
    EXPECT_NE(seen.find("float foo("), std::string::npos) << seen;
    EXPECT_NE(seen.find("float _foo("), std::string::npos) << seen;
}

TEST(CodegenGlsl, GeneratedFilesCanBeIncludedTogether)
{
    // DOOM_Ants includes the combined formulas.glsl from a header that two
    // shaders share, and a shader may also include a single-formula file.
    // Without guards the second include redefines the prelude and every
    // function it repeats, which is a GLSL compile error.
    auto templates = PhysicsTemplates::createAll();
    std::vector<const FormulaDefinition*> ptrs;
    for (const auto& t : templates) ptrs.push_back(&t);
    ASSERT_FALSE(ptrs.empty());

    const std::string combined = CodegenGlsl::generateFile(ptrs);
    const std::string single = CodegenGlsl::generateFile({ptrs.front()});
    const std::string seen =
        preprocessGuards(combined + single + combined);

    EXPECT_EQ(countOccurrences(seen, "float safeDiv("), 1u);
    for (const auto* f : ptrs)
    {
        const std::string sig =
            " " + CodegenGlsl::toGlslFunctionName(f->name) + "(";
        EXPECT_EQ(countOccurrences(seen, sig),
                  countOccurrences(preprocessGuards(combined), sig))
            << f->name;
    }
    // Guarding changes nothing for a single include.
    EXPECT_EQ(countOccurrences(preprocessGuards(combined), "float safeDiv("), 1u);
}

// ===========================================================================
// Safe-math parity: evaluator and codegen must agree on degenerate inputs
// ===========================================================================
//
// AUDIT.md §H12 / FIXPLAN E4. Before: evaluator guarded /0, sqrt(-x),
// log(<=0); codegen emitted bare math. LM fitter validated against safe
// evaluator → emitted shader was NaN. Tests here assert both paths now
// emit or express the safe-math wrappers.

TEST(SafeMathParity, CodegenCppEmitsSafeDivOnDivision)
{
    auto div = ExprNode::binaryOp("/",
        ExprNode::variable("a"), ExprNode::variable("b"));
    std::string code = CodegenCpp::emitExpression(*div, {});
    EXPECT_NE(code.find("SafeMath::safeDiv"), std::string::npos)
        << "Emitted C++ must use safeDiv, not bare /, for parity with "
           "ExpressionEvaluator (AUDIT.md §H12).";
    EXPECT_EQ(code.find(" / "), std::string::npos)
        << "Emitted C++ must not contain bare ' / ' for the division op.";
}

TEST(SafeMathParity, CodegenCppEmitsSafeSqrtAndLog)
{
    auto sq = ExprNode::unaryOp("sqrt", ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*sq, {}).find("SafeMath::safeSqrt"),
              std::string::npos);

    auto lg = ExprNode::unaryOp("log", ExprNode::variable("x"));
    EXPECT_NE(CodegenCpp::emitExpression(*lg, {}).find("SafeMath::safeLog"),
              std::string::npos);
}

TEST(SafeMathParity, CodegenCppEmitsSafePowOnPow)
{
    // AUDIT M11: emitted C++ must wrap pow in safePow so pow(-x, 0.5)
    // projects to 0 instead of returning NaN and poisoning the fitter.
    auto pw = ExprNode::binaryOp("pow",
        ExprNode::variable("a"), ExprNode::variable("b"));
    std::string code = CodegenCpp::emitExpression(*pw, {});
    EXPECT_NE(code.find("SafeMath::safePow"), std::string::npos)
        << "Emitted C++ must use safePow, not bare std::pow, for parity with "
           "ExpressionEvaluator (AUDIT M11).";
    EXPECT_EQ(code.find("std::pow"), std::string::npos)
        << "Emitted C++ must not contain bare std::pow for the pow op.";
}

TEST(SafeMathParity, CodegenGlslEmitsSafeDivAndHelpers)
{
    auto div = ExprNode::binaryOp("/",
        ExprNode::variable("a"), ExprNode::variable("b"));
    EXPECT_NE(CodegenGlsl::emitExpression(*div, {}).find("safeDiv("),
              std::string::npos);

    auto sq = ExprNode::unaryOp("sqrt", ExprNode::variable("x"));
    EXPECT_NE(CodegenGlsl::emitExpression(*sq, {}).find("safeSqrt("),
              std::string::npos);

    auto lg = ExprNode::unaryOp("log", ExprNode::variable("x"));
    EXPECT_NE(CodegenGlsl::emitExpression(*lg, {}).find("safeLog("),
              std::string::npos);

    auto pw = ExprNode::binaryOp("pow",
        ExprNode::variable("a"), ExprNode::variable("b"));
    EXPECT_NE(CodegenGlsl::emitExpression(*pw, {}).find("safePow("),
              std::string::npos);
}

TEST(SafeMathParity, GlslPreludeDefinesEveryHelper)
{
    std::string prelude = CodegenGlsl::safeMathPrelude();
    EXPECT_NE(prelude.find("float safeDiv"), std::string::npos);
    EXPECT_NE(prelude.find("float safeSqrt"), std::string::npos);
    EXPECT_NE(prelude.find("float safeLog"), std::string::npos);
    EXPECT_NE(prelude.find("float safePow"), std::string::npos);
    EXPECT_NE(prelude.find("float safeMod"), std::string::npos);
}

// 3D_E-1117: the evaluator cut the quotient towards zero and GLSL's mod()
// rounds it down, so the two differed whenever one operand was negative.
TEST(SafeMathParity, ModTakesTheSignOfItsDivisorAndNeverReachesIt_1117)
{
    ExpressionEvaluator eval;
    const auto mod = ExprNode::binaryOp("mod", ExprNode::variable("a"), ExprNode::variable("b"));
    const auto run = [&](float a, float b) { return eval.evaluate(*mod, {{"a", a}, {"b", b}}); };

    EXPECT_FLOAT_EQ(run(7.0f, 3.0f), 1.0f);
    EXPECT_FLOAT_EQ(run(-1.0f, 3.0f), 2.0f);
    EXPECT_FLOAT_EQ(run(1.0f, -3.0f), -2.0f);
    EXPECT_FLOAT_EQ(run(-7.0f, -3.0f), -1.0f);
    EXPECT_FLOAT_EQ(run(-6.0f, 3.0f), 0.0f);
    EXPECT_FLOAT_EQ(run(5.0f, 0.0f), 0.0f);
    // -1e-10 + 3 rounds to 3, which is outside the range [0, 3).
    EXPECT_FLOAT_EQ(run(-1e-10f, 3.0f), 0.0f);
}

TEST(SafeMathParity, BothGeneratorsWriteModAsTheSharedHelper_1117)
{
    const auto mod = ExprNode::binaryOp("mod", ExprNode::variable("a"), ExprNode::variable("b"));
    EXPECT_EQ(CodegenCpp::emitExpression(*mod, {}), "Vestige::SafeMath::safeMod(a, b)");
    EXPECT_EQ(CodegenGlsl::emitExpression(*mod, {}), "safeMod(a, b)");
    EXPECT_EQ(CodegenGlsl::emitExpression(*mod, {}, "xr_"), "xr_safeMod(a, b)");
}

// 3D_E-1118: "(--0.5)" is a decrement of a constant, which no compiler takes.
TEST(CodegenBoth, NegatingANegativeConstantWritesNoDecrement_1118)
{
    const auto literal = ExprNode::unaryOp("negate", ExprNode::literal(-0.5f));
    const auto coefficient = ExprNode::unaryOp("negate", ExprNode::variable("k"));
    const std::map<std::string, float> fitted = {{"k", -0.25f}};
    for (const ExprNode* node : {literal.get(), coefficient.get()})
    {
        EXPECT_EQ(CodegenCpp::emitExpression(*node, fitted).find("--"), std::string::npos)
            << CodegenCpp::emitExpression(*node, fitted);
        EXPECT_EQ(CodegenGlsl::emitExpression(*node, fitted).find("--"), std::string::npos)
            << CodegenGlsl::emitExpression(*node, fitted);
    }
}

TEST(SafeMathParity, EvaluatorAndHelpersAgreeOnDegenerateInputs)
{
    // Evaluator now routes through SafeMath; assert the contract still
    // holds on the exact degenerate inputs that used to diverge.
    ExpressionEvaluator eval;

    // Divide by zero → 0 (not inf/NaN).
    auto div = ExprNode::binaryOp("/",
        ExprNode::literal(1.0f), ExprNode::literal(0.0f));
    EXPECT_FLOAT_EQ(eval.evaluate(*div, {}), 0.0f);

    // sqrt(-x) → sqrt(|x|).
    auto sq = ExprNode::unaryOp("sqrt", ExprNode::literal(-9.0f));
    EXPECT_FLOAT_EQ(eval.evaluate(*sq, {}), 3.0f);

    // log(-x) → 0.
    auto lg = ExprNode::unaryOp("log", ExprNode::literal(-1.0f));
    EXPECT_FLOAT_EQ(eval.evaluate(*lg, {}), 0.0f);

    // log(0) → 0.
    auto lgz = ExprNode::unaryOp("log", ExprNode::literal(0.0f));
    EXPECT_FLOAT_EQ(eval.evaluate(*lgz, {}), 0.0f);
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 14 Sc3 — scalar evaluator must reject vector ops with
// a clear error that names the codegen split. Pre-Sc3 the generic
// "Unknown binary op: dot" left Workbench LM fits to silently fail; the
// new message points at the design boundary.
// ---------------------------------------------------------------------------

TEST(ExpressionEvalVectorOps, DotThrowsWithDescriptiveMessage_Sc3)
{
    ExpressionEvaluator eval;
    auto dot = ExprNode::binaryOp("dot",
        ExprNode::literal(1.0f), ExprNode::literal(2.0f));

    try
    {
        eval.evaluate(*dot, {});
        FAIL() << "expected std::runtime_error for vector op";
    }
    catch (const std::runtime_error& e)
    {
        const std::string what = e.what();
        EXPECT_NE(what.find("dot"), std::string::npos)
            << "error message should name the offending op: " << what;
        EXPECT_NE(what.find("scalar"), std::string::npos)
            << "error message should explain the scalar/vector split: " << what;
    }
}

TEST(ExpressionEvalVectorOps, ScalarBinaryOpsStillEvaluate_Sc3)
{
    // Sc3 must NOT regress the scalar ops — make sure adding the dot
    // special case didn't accidentally short-circuit the +/-/*/% path.
    ExpressionEvaluator eval;
    auto sum = ExprNode::binaryOp("+",
        ExprNode::literal(2.0f), ExprNode::literal(3.0f));
    EXPECT_FLOAT_EQ(eval.evaluate(*sum, {}), 5.0f);

    auto prod = ExprNode::binaryOp("*",
        ExprNode::literal(4.0f), ExprNode::literal(0.5f));
    EXPECT_FLOAT_EQ(eval.evaluate(*prod, {}), 2.0f);
}

TEST(SafeMathParity, HelpersMatchEvaluatorPrecisely)
{
    // Direct call into the helper namespace — the point is the *same
    // function body* lives in eval and codegen. The evaluator test above
    // proves eval calls the helpers; this test pins the helpers'
    // concrete contracts.
    EXPECT_FLOAT_EQ(SafeMath::safeDiv(1.0f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(SafeMath::safeDiv(6.0f, 3.0f), 2.0f);
    EXPECT_FLOAT_EQ(SafeMath::safeSqrt(-16.0f), 4.0f);
    EXPECT_FLOAT_EQ(SafeMath::safeSqrt(16.0f), 4.0f);
    EXPECT_FLOAT_EQ(SafeMath::safeLog(0.0f), 0.0f);
    EXPECT_FLOAT_EQ(SafeMath::safeLog(-5.0f), 0.0f);
    EXPECT_NEAR(SafeMath::safeLog(2.71828f), 1.0f, 1e-4f);

    // AUDIT M11: safePow degenerate-math contract.
    EXPECT_FLOAT_EQ(SafeMath::safePow(2.0f, 3.0f), 8.0f);            // identity
    EXPECT_FLOAT_EQ(SafeMath::safePow(-2.0f, 3.0f), -8.0f);          // integer exponent passes through
    EXPECT_FLOAT_EQ(SafeMath::safePow(-2.0f, 2.0f), 4.0f);           // integer exponent passes through
    EXPECT_FLOAT_EQ(SafeMath::safePow(-4.0f, 0.5f), 0.0f);           // fractional exponent on negative → 0 (not NaN)
    EXPECT_FLOAT_EQ(SafeMath::safePow(0.0f, 0.0f), 1.0f);            // 0^0 matches std::pow
    EXPECT_FLOAT_EQ(SafeMath::safePow(3.0f, 0.0f), 1.0f);
    EXPECT_NEAR(SafeMath::safePow(4.0f, 0.5f), 2.0f, 1e-5f);
    EXPECT_FALSE(std::isnan(SafeMath::safePow(-1.0f, 0.3333f)));     // invariant: never NaN
}

// The results of generated code are compared with the evaluator's in
// test_formula_glsl_snippet.cpp, which has a GL context to run it in.
TEST(CodegenBoth, CoefficientsAreInlinedAndInputsNamed)
{
    const auto formula = PhysicsTemplates::createAerodynamicDrag();
    const auto* expr = formula.getExpression();
    ASSERT_NE(expr, nullptr);

    for (const std::string& code : {CodegenCpp::emitExpression(*expr, formula.coefficients),
                                    CodegenGlsl::emitExpression(*expr, formula.coefficients)})
    {
        EXPECT_NE(code.find("0.47"), std::string::npos) << code;  // Cd
        EXPECT_EQ(code.find("Cd"), std::string::npos) << code;
        EXPECT_NE(code.find("vDotN"), std::string::npos) << code;
    }
}

// ===========================================================================
// LUT Generator
// ===========================================================================

TEST(LutGenerator, Generate1D)
{
    // Generate a 1D LUT for exp(-alpha * depth), alpha=0.4
    auto formula = PhysicsTemplates::createBeerLambert();

    LutAxisDef axis;
    axis.variableName = "depth";
    axis.minValue = 0.0f;
    axis.maxValue = 10.0f;
    axis.resolution = 64;

    auto result = LutGenerator::generate(formula, {axis}, QualityTier::FULL,
                                          {{"I0", 1.0f}});

    EXPECT_TRUE(result.success);
    EXPECT_EQ(result.data.size(), 64u);
    EXPECT_EQ(result.axes.size(), 1u);

    // At depth=0, should be ~1.0 (I0 * exp(0))
    EXPECT_NEAR(result.data[0], 1.0f, 0.01f);

    // At depth=10, should be small (exp(-4.0) ~ 0.018)
    EXPECT_NEAR(result.data[63], std::exp(-4.0f), 0.01f);
}

// A value the caller passes for a coefficient's name is the caller's choice,
// not a default to overwrite (3D_E-0874).
TEST(LutGenerator, CallerValueBeatsACoefficientDefault)
{
    auto formula = PhysicsTemplates::createBeerLambert();
    ASSERT_EQ(formula.coefficients.count("alpha"), 1u);

    LutAxisDef axis{"depth", 0.0f, 10.0f, 64};
    auto result = LutGenerator::generate(formula, {axis}, QualityTier::FULL,
                                          {{"I0", 1.0f}, {"alpha", 0.0f}});
    ASSERT_TRUE(result.success);

    // With alpha = 0 nothing is absorbed: exp(0) at every depth.
    EXPECT_NEAR(result.data[63], 1.0f, 0.001f);
}

TEST(LutGenerator, Generate2D)
{
    // 2D LUT for fresnel: varies cosTheta
    auto formula = PhysicsTemplates::createFresnelSchlick();

    // We'll sample over two axes even though formula has 1 input —
    // use F0 as a variable instead of coefficient for this test
    FormulaDefinition modifiedFormula = formula.clone();
    modifiedFormula.inputs.push_back({"F0", FormulaValueType::FLOAT, "", 0.02f});
    modifiedFormula.coefficients.clear();

    LutAxisDef axis1{"cosTheta", 0.0f, 1.0f, 32};
    LutAxisDef axis2{"F0", 0.0f, 0.1f, 16};

    auto result = LutGenerator::generate(modifiedFormula, {axis1, axis2});

    EXPECT_TRUE(result.success);
    EXPECT_EQ(result.data.size(), 32u * 16u);
}

TEST(LutGenerator, InvalidAxes)
{
    auto formula = PhysicsTemplates::createBeerLambert();

    // No axes
    auto r1 = LutGenerator::generate(formula, {});
    EXPECT_FALSE(r1.success);

    // Resolution too small
    LutAxisDef badAxis{"depth", 0.0f, 10.0f, 1};
    auto r2 = LutGenerator::generate(formula, {badAxis});
    EXPECT_FALSE(r2.success);
}

TEST(LutGenerator, FnvHashConsistency)
{
    // Same input should always produce same hash
    EXPECT_EQ(LutGenerator::fnv1aHash("depth"), LutGenerator::fnv1aHash("depth"));
    // Different inputs should produce different hashes
    EXPECT_NE(LutGenerator::fnv1aHash("depth"), LutGenerator::fnv1aHash("angle"));
}

// ===========================================================================
// LUT File I/O
// ===========================================================================

class LutFileTest : public ::testing::Test
{
protected:
    std::string tmpPath;

    void SetUp() override
    {
        // Named after the process and the test, so runs side by side do not
        // write each other's file.
        tmpPath = (std::filesystem::temp_directory_path()
                   / ("vestige_lut_" + Testing::vestigeTestStamp() + ".vlut")).string();
    }

    void TearDown() override
    {
        std::remove(tmpPath.c_str());
    }

    // The file's header: magic, version, dimensions, three axis sizes, value
    // type, flags. A 16-byte entry per axis follows, then the samples.
    static constexpr std::size_t MAGIC_AT = 0;
    static constexpr std::size_t VERSION_AT = 4;
    static constexpr std::size_t DIMENSIONS_AT = 8;
    static constexpr std::size_t AXIS_SIZES_AT = 12;
    static constexpr std::size_t VALUE_TYPE_AT = 24;
    static constexpr std::size_t FLAGS_AT = 28;
    static constexpr std::size_t HEADER_BYTES = 32;
    // The first axis's range, after its name hash.
    static constexpr std::size_t AXIS_MIN_AT = HEADER_BYTES + 4;
    static constexpr std::size_t AXIS_MAX_AT = HEADER_BYTES + 8;
    static constexpr std::size_t AXIS_BYTES = 16;

    /// The bytes of a table the loader accepts, with this many axes.
    std::string validTable(std::size_t axisCount) const
    {
        std::vector<LutAxisDef> axes = {{"distance", 0.0f, 100.0f, 16}, {"b", 0.0f, 1.0f, 2},
                                        {"c", 0.0f, 1.0f, 2}};
        axes.resize(axisCount);
        const auto result = LutGenerator::generate(PhysicsTemplates::createExponentialFog(), axes);
        EXPECT_TRUE(LutGenerator::writeToFile(result, tmpPath));
        std::ifstream in(tmpPath, std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return buffer.str();
    }

    void writeTable(const std::string& bytes) const
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }

    static void patch(std::string& bytes, std::size_t at, uint32_t value)
    {
        ASSERT_LE(at + sizeof(value), bytes.size());
        std::memcpy(&bytes[at], &value, sizeof(value));
    }

    /// Whether the table still loads with one header field changed.
    bool loadsWith(std::string bytes, std::size_t at, uint32_t value) const
    {
        patch(bytes, at, value);
        writeTable(bytes);
        LutLoader loader;
        return loader.loadFromFile(tmpPath);
    }
};

TEST_F(LutFileTest, WriteAndReadBack)
{
    auto formula = PhysicsTemplates::createBeerLambert();

    LutAxisDef axis{"depth", 0.0f, 10.0f, 32};
    auto result = LutGenerator::generate(formula, {axis}, QualityTier::FULL,
                                          {{"I0", 1.0f}});
    ASSERT_TRUE(result.success);

    ASSERT_TRUE(LutGenerator::writeToFile(result, tmpPath));

    LutLoader loader;
    ASSERT_TRUE(loader.loadFromFile(tmpPath));

    EXPECT_EQ(loader.dimensions(), 1);
    EXPECT_TRUE(loader.isLoaded());

    // Sample at depth=0 should be ~1.0
    EXPECT_NEAR(loader.sample1D(0.0f), 1.0f, 0.02f);

    // Sample at depth=5 should be ~exp(-2.0)
    EXPECT_NEAR(loader.sample1D(5.0f), std::exp(-2.0f), 0.02f);

    // Sample at depth=10 should be ~exp(-4.0)
    EXPECT_NEAR(loader.sample1D(10.0f), std::exp(-4.0f), 0.02f);
}

TEST_F(LutFileTest, WriteAndRead2D)
{
    // Create a simple 2D formula: x * y
    FormulaDefinition formula;
    formula.name = "test_multiply";
    formula.category = "test";
    formula.description = "x * y";
    formula.inputs = {
        {"x", FormulaValueType::FLOAT, "", 0.0f},
        {"y", FormulaValueType::FLOAT, "", 0.0f}
    };
    formula.output = {FormulaValueType::FLOAT, ""};
    formula.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("x"), ExprNode::variable("y"));

    LutAxisDef xAxis{"x", 0.0f, 4.0f, 32};
    LutAxisDef yAxis{"y", 0.0f, 4.0f, 32};

    auto result = LutGenerator::generate(formula, {xAxis, yAxis});
    ASSERT_TRUE(result.success);
    ASSERT_TRUE(LutGenerator::writeToFile(result, tmpPath));

    LutLoader loader;
    ASSERT_TRUE(loader.loadFromFile(tmpPath));
    EXPECT_EQ(loader.dimensions(), 2);

    // Sample at (2, 3) should be ~6.0
    EXPECT_NEAR(loader.sample2D(2.0f, 3.0f), 6.0f, 0.3f);

    // Sample at (0, 0) should be ~0.0
    EXPECT_NEAR(loader.sample2D(0.0f, 0.0f), 0.0f, 0.01f);

    // Sample at (4, 4) should be ~16.0
    EXPECT_NEAR(loader.sample2D(4.0f, 4.0f), 16.0f, 0.01f);
}

// ===========================================================================
// LUT Loader — In-memory loading
// ===========================================================================

// 3D_E-0874: a load that failed part-way dropped the axes but kept the old
// samples, so the loader said it was loaded while having no axes. A failed
// load now leaves the table that was loaded before it untouched.
TEST_F(LutFileTest, FailedLoadKeepsTheTableAlreadyLoaded)
{
    auto formula = PhysicsTemplates::createExponentialFog();
    LutAxisDef axis{"distance", 0.0f, 100.0f, 128};
    auto result = LutGenerator::generate(formula, {axis});
    ASSERT_TRUE(result.success);
    ASSERT_TRUE(LutGenerator::writeToFile(result, tmpPath));

    std::string bytes;
    {
        std::ifstream in(tmpPath, std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        bytes = buffer.str();
    }
    const std::size_t headerBytes = 32;
    const std::size_t axisBytes = 16;
    ASSERT_GT(bytes.size(), headerBytes + axisBytes + 8);

    LutLoader loader;
    ASSERT_TRUE(loader.loadFromFile(tmpPath));

    // Cut inside the axis table, then inside the samples.
    for (std::size_t keep : {headerBytes + axisBytes / 2, headerBytes + axisBytes + 8})
    {
        {
            std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
            out.write(bytes.data(), static_cast<std::streamsize>(keep));
        }
        EXPECT_FALSE(loader.loadFromFile(tmpPath)) << "kept " << keep << " bytes";
        EXPECT_TRUE(loader.isLoaded()) << "kept " << keep << " bytes";
        ASSERT_EQ(loader.dimensions(), 1) << "kept " << keep << " bytes";
        EXPECT_NEAR(loader.sample1D(0.0f), 1.0f, 0.01f);
        EXPECT_NEAR(loader.sample1D(100.0f), std::exp(-1.0f), 0.02f);
    }
}

TEST(LutLoader, LoadFromResult)
{
    auto formula = PhysicsTemplates::createExponentialFog();

    LutAxisDef axis{"distance", 0.0f, 100.0f, 128};
    auto result = LutGenerator::generate(formula, {axis});
    ASSERT_TRUE(result.success);

    LutLoader loader;
    ASSERT_TRUE(loader.loadFromResult(result));
    EXPECT_EQ(loader.dimensions(), 1);

    // At distance=0, visibility=1.0
    EXPECT_NEAR(loader.sample1D(0.0f), 1.0f, 0.01f);

    // At distance=100, visibility=exp(-0.01*100)=exp(-1)~0.3679
    EXPECT_NEAR(loader.sample1D(100.0f), std::exp(-1.0f), 0.02f);
}

TEST(LutLoader, ClampOutOfRange)
{
    auto formula = PhysicsTemplates::createBeerLambert();

    LutAxisDef axis{"depth", 0.0f, 10.0f, 64};
    auto result = LutGenerator::generate(formula, {axis}, QualityTier::FULL,
                                          {{"I0", 1.0f}});
    ASSERT_TRUE(result.success);

    LutLoader loader;
    ASSERT_TRUE(loader.loadFromResult(result));

    // Out-of-range inputs should clamp to boundary values
    float atMin = loader.sample1D(-5.0f);
    EXPECT_NEAR(atMin, 1.0f, 0.01f);  // Clamped to depth=0

    float atMax = loader.sample1D(20.0f);
    float expectedMax = std::exp(-4.0f);
    EXPECT_NEAR(atMax, expectedMax, 0.02f);  // Clamped to depth=10
}

TEST(LutLoader, AnInputThatIsNotANumberGivesTheFirstValue_1704)
{
    // fog = exp(-0.01 * distance): 1 at the minimum of each axis.
    const auto formula = PhysicsTemplates::createExponentialFog();
    const float notANumber = std::numeric_limits<float>::quiet_NaN();
    const float infinite = std::numeric_limits<float>::infinity();

    LutLoader line;
    ASSERT_TRUE(line.loadFromResult(LutGenerator::generate(formula, {{"distance", 0.0f, 100.0f, 16}})));
    EXPECT_EQ(line.sample1D(notANumber), 1.0f);
    EXPECT_EQ(line.sample1D(-infinite), 1.0f);
    EXPECT_NEAR(line.sample1D(infinite), std::exp(-1.0f), 1e-6f);

    LutLoader cube;
    ASSERT_TRUE(cube.loadFromResult(LutGenerator::generate(
        formula, {{"distance", 0.0f, 100.0f, 4}, {"b", 0.0f, 1.0f, 2}, {"c", 0.0f, 1.0f, 2}})));
    EXPECT_EQ(cube.sample3D(notANumber, notANumber, notANumber), 1.0f);
}

TEST(LutLoader, ATableOverAVerySmallRangeIsSampled_1704)
{
    LutLoader loader;
    ASSERT_TRUE(loader.loadFromResult(LutGenerator::generate(
        PhysicsTemplates::createExponentialFog(), {{"distance", 0.0f, 1e-11f, 2}},
        QualityTier::FULL, {{"density", 1e11f}})));
    EXPECT_NEAR(loader.sample1D(1e-11f), std::exp(-1.0f), 1e-5f);
}

TEST(LutLoader, ATableIsNotMadeOverARangeItCouldNotBeLoadedWith_1704)
{
    const auto formula = PhysicsTemplates::createExponentialFog();
    for (const float end : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(),
                            std::numeric_limits<float>::infinity()})
    {
        const auto result = LutGenerator::generate(formula, {{"distance", 0.0f, end, 16}});
        EXPECT_FALSE(result.success) << end;
        EXPECT_NE(result.errorMessage.find("'distance'"), std::string::npos) << result.errorMessage;
    }
}

TEST(LutLoader, EmptyLoaderReturnsZero)
{
    LutLoader loader;
    EXPECT_FALSE(loader.isLoaded());
    EXPECT_FLOAT_EQ(loader.sample1D(5.0f), 0.0f);
    EXPECT_FLOAT_EQ(loader.sample2D(5.0f, 5.0f), 0.0f);
    EXPECT_FLOAT_EQ(loader.sample3D(5.0f, 5.0f, 5.0f), 0.0f);
}

// ===========================================================================
// LUT Loader — Invalid file handling
// ===========================================================================

TEST(LutLoader, RejectInvalidFile)
{
    LutLoader loader;
    EXPECT_FALSE(loader.loadFromFile("/nonexistent/path.vlut"));
}

// 3D_E-0874: the header's value type and flags were never read, so a table
// stored in some other number format would load as garbage floats.
TEST_F(LutFileTest, RejectsAValueTypeOrFlagItCannotRead)
{
    const std::string table = validTable(1);
    EXPECT_TRUE(loadsWith(table, VALUE_TYPE_AT, 0u)) << "the unpatched value type must load";
    EXPECT_FALSE(loadsWith(table, VALUE_TYPE_AT, 1u)) << "a value type other than float32 loaded";
    EXPECT_FALSE(loadsWith(table, FLAGS_AT, 0x80u)) << "an unknown flag loaded";
}

// Each table is whole but for the one field.
TEST_F(LutFileTest, RejectsAWrongMagicVersionOrDimensionCount)
{
    const std::string table = validTable(1);
    EXPECT_TRUE(loadsWith(table, MAGIC_AT, VLUT_MAGIC)) << "the unpatched table must load";
    EXPECT_FALSE(loadsWith(table, MAGIC_AT, 0xDEADBEEFu));
    EXPECT_FALSE(loadsWith(table, VERSION_AT, VLUT_VERSION + 1u));
    EXPECT_FALSE(loadsWith(table, DIMENSIONS_AT, 0u));
    // An unused axis size of 0 would refuse a fourth dimension as well, so the
    // log tells whether the count itself was checked.
    const std::string refusal = "LutLoader: invalid dimensions 4";
    const std::size_t before = Testing::countWarningsContaining(refusal);
    EXPECT_FALSE(loadsWith(table, DIMENSIONS_AT, 4u));
    EXPECT_EQ(Testing::countWarningsContaining(refusal), before + 1);
}

TEST_F(LutFileTest, RejectsAnAxisRangeThatIsNotFiniteAndRising_1704)
{
    constexpr uint32_t NAN_BITS = 0x7FC00000u;
    constexpr uint32_t INFINITY_BITS = 0x7F800000u;
    constexpr uint32_t ONE_BITS = 0x3F800000u;
    constexpr uint32_t MINUS_ONE_BITS = 0xBF800000u;
    const std::string table = validTable(1);  // from 0 to 100
    EXPECT_TRUE(loadsWith(table, AXIS_MAX_AT, ONE_BITS)) << "a good range must load";
    EXPECT_FALSE(loadsWith(table, AXIS_MIN_AT, NAN_BITS));
    EXPECT_FALSE(loadsWith(table, AXIS_MAX_AT, NAN_BITS));
    EXPECT_FALSE(loadsWith(table, AXIS_MAX_AT, INFINITY_BITS));
    EXPECT_FALSE(loadsWith(table, AXIS_MAX_AT, MINUS_ONE_BITS));
    EXPECT_FALSE(loadsWith(table, AXIS_MAX_AT, 0u)) << "an empty range loaded";
}

TEST_F(LutFileTest, RejectsAxisSizesWhoseProductOverflows)
{
    // 2^31 * 2^31 * 4 is 2^64, which wraps round to no samples at all.
    std::string table = validTable(3);
    patch(table, AXIS_SIZES_AT, 0x80000000u);
    patch(table, AXIS_SIZES_AT + 4, 0x80000000u);
    EXPECT_FALSE(loadsWith(table, AXIS_SIZES_AT + 8, 4u));
}

TEST_F(LutFileTest, RejectsATableOverTheSampleCap)
{
    // One sample over the loader's cap of 64 Mi. The file really is that
    // long, so running out of data cannot be what refuses it. On most
    // file systems growing it writes nothing: the added part is a hole that
    // reads as zeros. NTFS reserves the space.
    const uint32_t samples = 64u * 1024u * 1024u + 1u;
    std::string table = validTable(1);
    patch(table, AXIS_SIZES_AT, samples);
    writeTable(table);
    std::filesystem::resize_file(
        tmpPath, HEADER_BYTES + AXIS_BYTES + std::uintmax_t{samples} * sizeof(float));
    LutLoader loader;
    EXPECT_FALSE(loader.loadFromFile(tmpPath));
}

// ===========================================================================
// All Physics Templates — Codegen smoke test
// ===========================================================================

TEST(CodegenSmoke, AllTemplatesGenerateValidCpp)
{
    auto templates = PhysicsTemplates::createAll();
    for (const auto& tmpl : templates)
    {
        std::string code = CodegenCpp::generateFunction(tmpl);
        EXPECT_NE(code.find("inline"), std::string::npos)
            << "Template '" << tmpl.name << "' missing 'inline'";
        EXPECT_NE(code.find("return"), std::string::npos)
            << "Template '" << tmpl.name << "' missing 'return'";
    }
}

TEST(CodegenSmoke, AllTemplatesGenerateValidGlsl)
{
    auto templates = PhysicsTemplates::createAll();
    for (const auto& tmpl : templates)
    {
        std::string code = CodegenGlsl::generateFunction(tmpl);
        EXPECT_EQ(code.find("std::"), std::string::npos)
            << "Template '" << tmpl.name << "' contains 'std::' in GLSL";
        EXPECT_NE(code.find("return"), std::string::npos)
            << "Template '" << tmpl.name << "' missing 'return'";
    }
}

TEST(CodegenSmoke, AllTemplatesGenerateLut1D)
{
    auto templates = PhysicsTemplates::createAll();
    for (const auto& tmpl : templates)
    {
        if (tmpl.inputs.empty())
            continue;

        // Generate a 1D LUT over the first input
        LutAxisDef axis;
        axis.variableName = tmpl.inputs[0].name;
        axis.minValue = tmpl.inputs[0].defaultValue;
        axis.maxValue = tmpl.inputs[0].defaultValue + 10.0f;
        axis.resolution = 16;

        auto result = LutGenerator::generate(tmpl, {axis});
        EXPECT_TRUE(result.success)
            << "LUT generation failed for '" << tmpl.name << "': "
            << result.errorMessage;
    }
}

// ---------------------------------------------------------------------------
// Phase 10.9 Sc2 — recursion-depth caps on tree builders + evaluator
// ---------------------------------------------------------------------------

namespace {

/// Build a chain of `depth` nested unary `negate` ops around a literal.
/// Each level adds one stack frame to evalNode / fromJsonImpl, so a chain
/// past kMaxFormulaDepth (256) must be rejected before the cap fires.
std::unique_ptr<ExprNode> buildNegateChain(int depth)
{
    std::unique_ptr<ExprNode> node = ExprNode::literal(1.0f);
    for (int i = 0; i < depth; ++i)
    {
        node = ExprNode::unaryOp("negate", std::move(node));
    }
    return node;
}

}  // namespace

TEST(FormulaDepthCap, EvalNodeRejectsDeepUnaryChain_Sc2)
{
    auto deep = buildNegateChain(1024);  // > kMaxFormulaDepth = 256
    ExpressionEvaluator eval;
    EXPECT_THROW(eval.evaluate(*deep, {}), std::runtime_error);
}

TEST(FormulaDepthCap, EvalNodeAcceptsShallowChain_Sc2)
{
    auto ok = buildNegateChain(128);  // well under cap
    ExpressionEvaluator eval;
    float result = eval.evaluate(*ok, {});
    // 128 negate ops on literal(1.0) → 1.0 (even count)
    EXPECT_FLOAT_EQ(result, 1.0f);
}

TEST(FormulaDepthCap, FromJsonRejectsDeepNesting_Sc2)
{
    // Build a JSON object representing 1024 nested unary {fn:negate}
    nlohmann::json node = 1.0f;  // bare number → LITERAL
    for (int i = 0; i < 1024; ++i)
    {
        nlohmann::json wrap;
        wrap["fn"]  = "negate";
        wrap["arg"] = std::move(node);
        node = std::move(wrap);
    }
    EXPECT_THROW(ExprNode::fromJson(node), std::runtime_error);
}

// Phase 10.9 Slice 18 Ts2 — Sc2 depth-cap coverage extended to the
// node-graph ↔ expression-tree converters. Pre-Slice-18 only
// `ExpressionEvaluator::evalNode` and `ExprNode::fromJson` were pinned;
// the matching `NodeGraph::toExpressionTree` (depth threaded through
// `nodeToExpr`) and `NodeGraph::fromExpressionTree` (depth threaded
// through `FromExprHelper::buildNode`) cap can regress silently.

TEST(FormulaDepthCap, ToExpressionTreeRejectsDeepUnaryChain_Sc2)
{
    // Build a node graph: literal -> chain of 1024 negate nodes -> output.
    NodeGraph g;
    Node lit = NodeGraph::createLiteralNode(1.0f);
    NodeId prev = g.addNode(lit);
    NodeId head = prev;

    for (int i = 0; i < 1024; ++i)
    {
        Node neg = NodeGraph::createFunctionNode("negate");
        const NodeId next = g.addNode(neg);
        // Connect prev.output → next.input (port 0 of each side).
        const Node* prevNode = g.getNode(prev);
        const Node* nextNode = g.getNode(next);
        ASSERT_NE(prevNode, nullptr);
        ASSERT_NE(nextNode, nullptr);
        g.connect(prev, prevNode->outputs[0].id,
                  next, nextNode->inputs[0].id);
        head = next;
        prev = next;
    }

    // 1024-deep negate chain exceeds kMaxFormulaDepth = 256.
    // toExpressionTree must return nullptr (the public failure
    // signal) rather than crash from C++ stack overflow.
    auto tree = g.toExpressionTree(head);
    EXPECT_EQ(tree, nullptr)
        << "NodeGraph::toExpressionTree must reject chains past the "
           "kMaxFormulaDepth cap (Sc2 invariant)";
}

TEST(FormulaDepthCap, FromExpressionTreeRejectsDeepUnaryChain_Sc2)
{
    // Build a 1024-deep negate chain directly as ExprNode.
    auto deep = buildNegateChain(1024);
    // fromExpressionTree must either return an empty graph or one
    // that doesn't recurse to overflow. The contract is "no crash on
    // hostile input"; the cap signals via fromExpressionTree's
    // internal early-exit and may leave the graph partial. Pin
    // "doesn't crash and stays bounded".
    EXPECT_NO_THROW({
        NodeGraph g = NodeGraph::fromExpressionTree(*deep);
        // Sanity: cap means we cannot have visited 1024 levels.
        EXPECT_LT(g.nodeCount(), 1024u + 1u);
    });
}
