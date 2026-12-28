// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file codegen_cpp.cpp
/// @brief C++ code generator implementation.
#include "formula/codegen_cpp.h"
#include "formula/codegen_glsl.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{

/// Strip CR/LF so free-text library fields cannot terminate a `///` comment.
/// Local copy of CodegenGlsl's helper -- both generators emit comments from
/// the same untrusted JSON, and only one of them was guarded.
std::string sanitizeComment(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text)
        out += (c == '\n' || c == '\r') ? ' ' : c;
    // A line ending in a backslash joins the next line to the comment, and
    // GCC joins them through trailing spaces too. Drop that tail.
    while (!out.empty() && (out.back() == '\\' || out.back() == ' ' || out.back() == '\t'))
        out.pop_back();
    return out;
}

}  // namespace

namespace Vestige
{

// ---------------------------------------------------------------------------
// Expression emission
// ---------------------------------------------------------------------------

std::string CodegenCpp::emitExpression(const ExprNode& node,
                                        const std::map<std::string, float>& coefficients)
{
    switch (node.type)
    {
    case ExprNodeType::LITERAL:
        return floatLiteral(node.value);

    case ExprNodeType::VARIABLE:
    {
        auto it = coefficients.find(node.name);
        if (it != coefficients.end())
        {
            return floatLiteral(it->second);
        }
        return node.name;
    }

    case ExprNodeType::BINARY_OP:
    {
        // A malformed node throws, as the evaluator does: writing a zero in
        // its place would export a broken formula as code that compiles.
        node.requireChildren(2, "BINARY_OP");
        const auto& left = *node.children[0];
        const auto& right = *node.children[1];

        std::string l = emitExpression(left, coefficients);
        std::string r = emitExpression(right, coefficients);

        if (node.op == "+" || node.op == "-" || node.op == "*")
        {
            return "(" + l + " " + node.op + " " + r + ")";
        }
        // AUDIT.md §H12 / FIXPLAN E4: emit safe division to match evaluator
        // semantics (divide-by-zero → 0, not NaN/inf). Without this, the
        // LM fitter validates coefficients under safe math, then the emitted
        // header crashes on degenerate inputs with different semantics.
        if (node.op == "/")
        {
            return "Vestige::SafeMath::safeDiv(" + l + ", " + r + ")";
        }
        if (node.op == "pow")
        {
            return "Vestige::SafeMath::safePow(" + l + ", " + r + ")";
        }
        if (node.op == "min")
        {
            return "std::min(" + l + ", " + r + ")";
        }
        if (node.op == "max")
        {
            return "std::max(" + l + ", " + r + ")";
        }
        if (node.op == "mod")
        {
            return "Vestige::SafeMath::safeMod(" + l + ", " + r + ")";
        }
        if (node.op == "dot")
        {
            return "glm::dot(" + l + ", " + r + ")";
        }
        // Validated at ExprNode construction (AUDIT.md §H11); reaching here
        // means the tree was mutated post-construction with a disallowed op.
        throw std::runtime_error(
            "CodegenCpp: unknown binary op '" + node.op +
            "' — not in allowlist (AUDIT.md §H11)");
    }

    case ExprNodeType::UNARY_OP:
    {
        node.requireChildren(1, "UNARY_OP");
        std::string arg = emitExpression(*node.children[0], coefficients);

        // The inner brackets keep a negative constant from giving "--".
        if (node.op == "negate")
            return "(-(" + arg + "))";
        if (node.op == "saturate")
            return "std::clamp(" + arg + ", 0.0f, 1.0f)";
        // glm::sign gives 1, -1 or 0 as the evaluator does, and names the
        // argument once: a ternary doubled the code at each nested sign.
        if (node.op == "sign")
            return "glm::sign(" + arg + ")";

        // Safe-math wrappers for ops that the evaluator guards against
        // degenerate inputs (AUDIT.md §H12 / FIXPLAN E4).
        if (node.op == "sqrt")
            return "Vestige::SafeMath::safeSqrt(" + arg + ")";
        if (node.op == "log")
            return "Vestige::SafeMath::safeLog(" + arg + ")";

        // Standard math functions that need no domain guards.
        static const std::unordered_set<std::string> kStdMathFns = {
            "sin", "cos", "abs", "exp", "floor", "ceil"
        };
        if (kStdMathFns.count(node.op) == 0)
        {
            throw std::runtime_error(
                "CodegenCpp: unknown unary op '" + node.op +
                "' — not in allowlist (AUDIT.md §H11)");
        }
        return "std::" + node.op + "(" + arg + ")";
    }

    case ExprNodeType::CONDITIONAL:
    {
        node.requireChildren(3, "CONDITIONAL");
        std::string cond = emitExpression(*node.children[0], coefficients);
        std::string thenExpr = emitExpression(*node.children[1], coefficients);
        std::string elseExpr = emitExpression(*node.children[2], coefficients);
        return "(" + cond + " != 0.0f ? " + thenExpr + " : " + elseExpr + ")";
    }
    }

    return "0.0f";
}

// ---------------------------------------------------------------------------
// Function generation
// ---------------------------------------------------------------------------

std::string CodegenCpp::generateFunction(const FormulaDefinition& formula,
                                          QualityTier tier)
{
    const ExprNode* expr = formula.getExpression(tier);
    if (!expr)
        return "// No expression for formula: " + formula.name + "\n";

    // A variable that is neither an input nor a coefficient would be written
    // as a bare name and fail to compile in the generated header, far from
    // the formula at fault. The evaluator throws for it; so does this.
    std::vector<std::string> used;
    expr->collectVariables(used);
    for (const std::string& name : used)
    {
        const bool isInput = std::any_of(formula.inputs.begin(), formula.inputs.end(),
            [&name](const FormulaInput& input) { return input.name == name; });
        if (!isInput && formula.coefficients.count(name) == 0)
        {
            throw std::runtime_error("CodegenCpp: undefined variable '" + name
                                     + "' in formula '" + formula.name + "'");
        }
    }

    std::ostringstream out;

    // Comment with formula description
    // Sanitised: library JSON is documented as untrusted input, and a raw CR/LF
    // in `description` or `source` terminates the `///` comment so the rest of
    // the field becomes emitted C++ in a header that is compiled into the
    // engine. CodegenGlsl has had sanitizeComment() for exactly this; the C++
    // generator did not.
    out << "/// @brief " << sanitizeComment(formula.description) << "\n";
    if (!formula.source.empty())
        out << "/// @note Source: " << sanitizeComment(formula.source) << "\n";

    // Function signature
    std::string funcName = toCppFunctionName(formula.name);
    std::string retType = toCppType(formula.output.type);
    out << "inline " << retType << " " << funcName << "(";

    bool first = true;
    for (const auto& input : formula.inputs)
    {
        if (!first)
            out << ", ";
        out << toCppParamType(input.type) << " " << input.name;
        first = false;
    }
    out << ")\n{\n";

    // Function body — single return statement with inlined expression
    std::string body = emitExpression(*expr, formula.coefficients);
    out << "    return " << body << ";\n";
    out << "}\n";

    return out.str();
}

std::string CodegenCpp::generateHeader(const std::vector<const FormulaDefinition*>& formulas,
                                        QualityTier tier)
{
    std::ostringstream out;

    out << "/// @file formulas.h\n";
    out << "/// @brief Generated formula functions — DO NOT EDIT.\n";
    out << "/// Generated by FormulaCompiler from the Vestige formula library.\n";
    out << "#pragma once\n\n";
    out << "#include <algorithm>\n";
    out << "#include <cmath>\n";
    // floatLiteral() writes an infinite or NaN value as std::numeric_limits.
    out << "#include <limits>\n";
    out << "#include <glm/glm.hpp>\n";
    // AUDIT.md §H12 / FIXPLAN E4: safe-math helpers keep emitted functions
    // behaviourally identical to the tree-walking evaluator the LM curve
    // fitter validates coefficients against.
    out << "#include \"formula/safe_math.h\"\n\n";
    out << "namespace Vestige::Formulas\n{\n\n";

    for (const auto* formula : formulas)
    {
        if (!formula)
            continue;
        out << generateFunction(*formula, tier);
        out << "\n";
    }

    out << "} // namespace Vestige::Formulas\n";
    return out.str();
}

// ---------------------------------------------------------------------------
// Name conversion: snake_case -> camelCase
// ---------------------------------------------------------------------------

std::string CodegenCpp::toCppFunctionName(const std::string& formulaName)
{
    std::string result;
    result.reserve(formulaName.size());

    // One leading underscore stays, so "_1foo" and "_" remain identifiers.
    const size_t start = (!formulaName.empty() && formulaName[0] == '_') ? 1 : 0;
    if (start == 1)
        result += '_';

    bool capitalizeNext = false;
    for (size_t i = start; i < formulaName.size(); ++i)
    {
        const char c = formulaName[i];
        if (c == '_')
        {
            capitalizeNext = true;
        }
        else
        {
            if (capitalizeNext)
            {
                result += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                capitalizeNext = false;
            }
            else
            {
                result += c;
            }
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Type conversions
// ---------------------------------------------------------------------------

std::string CodegenCpp::toCppType(FormulaValueType type)
{
    switch (type)
    {
    case FormulaValueType::FLOAT: return "float";
    case FormulaValueType::VEC2:  return "glm::vec2";
    case FormulaValueType::VEC3:  return "glm::vec3";
    case FormulaValueType::VEC4:  return "glm::vec4";
    }
    return "float";
}

std::string CodegenCpp::toCppParamType(FormulaValueType type)
{
    switch (type)
    {
    case FormulaValueType::FLOAT: return "float";
    case FormulaValueType::VEC2:  return "const glm::vec2&";
    case FormulaValueType::VEC3:  return "const glm::vec3&";
    case FormulaValueType::VEC4:  return "const glm::vec4&";
    }
    return "float";
}

// ---------------------------------------------------------------------------
// Float literal formatting
// ---------------------------------------------------------------------------

std::string CodegenCpp::floatLiteral(float val)
{
    // Handle special values
    if (std::isnan(val))
        return "std::numeric_limits<float>::quiet_NaN()";
    if (std::isinf(val))
        return val > 0 ? "std::numeric_limits<float>::infinity()"
                       : "(-std::numeric_limits<float>::infinity())";

    // A finite value is written with the same digits in both languages;
    // C++ adds the suffix.
    return CodegenGlsl::floatLiteral(val) + "f";
}

} // namespace Vestige
