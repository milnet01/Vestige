// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file codegen_glsl.cpp
/// @brief GLSL code generator implementation.
#include "formula/codegen_glsl.h"
#include "formula/safe_math.h"

#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace Vestige
{

namespace
{

// Collapse a free-text field to a single line for safe embedding in a GLSL
// `//` comment. description/source/name come from the (possibly untrusted)
// library JSON; a `\n`/`\r` would terminate the comment and turn the
// remainder into emitted code. Replace CR/LF with a space (AUDIT.md §H11
// comment-injection sibling to the identifier validation in
// FormulaDefinition::fromJson).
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

// Format the accuracy/R² provenance value. Canonical closed-form formulas
// ship accuracy=1.0 ("exact closed form, not a fit"); the source string
// disambiguates the one tunable template.
std::string formatAccuracy(float accuracy)
{
    std::ostringstream oss;
    oss << std::setprecision(6) << accuracy;
    return oss.str();
}

} // namespace

// ---------------------------------------------------------------------------
// Expression emission
// ---------------------------------------------------------------------------

std::string CodegenGlsl::emitExpression(const ExprNode& node,
                                         const std::map<std::string, float>& coefficients,
                                         const std::string& namePrefix)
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

        std::string l = emitExpression(left, coefficients, namePrefix);
        std::string r = emitExpression(right, coefficients, namePrefix);

        if (node.op == "+" || node.op == "-" || node.op == "*")
        {
            return "(" + l + " " + node.op + " " + r + ")";
        }
        // AUDIT.md §H12 / FIXPLAN E4: safe division to match evaluator.
        if (node.op == "/")
        {
            return namePrefix + "safeDiv(" + l + ", " + r + ")";
        }
        if (node.op == "pow")
        {
            return namePrefix + "safePow(" + l + ", " + r + ")";
        }
        if (node.op == "min")
        {
            return "min(" + l + ", " + r + ")";
        }
        if (node.op == "max")
        {
            return "max(" + l + ", " + r + ")";
        }
        if (node.op == "mod")
        {
            return namePrefix + "safeMod(" + l + ", " + r + ")";
        }
        if (node.op == "dot")
        {
            return "dot(" + l + ", " + r + ")";
        }
        // Validated at ExprNode construction (AUDIT.md §H11); reaching here
        // means the tree was mutated post-construction with a disallowed op.
        throw std::runtime_error(
            "CodegenGlsl: unknown binary op '" + node.op +
            "' — not in allowlist (AUDIT.md §H11)");
    }

    case ExprNodeType::UNARY_OP:
    {
        node.requireChildren(1, "UNARY_OP");
        std::string arg = emitExpression(*node.children[0], coefficients, namePrefix);

        // The inner brackets keep a negative constant from giving "--".
        if (node.op == "negate")
            return "(-(" + arg + "))";
        if (node.op == "saturate")
            return "clamp(" + arg + ", 0.0, 1.0)";
        if (node.op == "sign")
            return "sign(" + arg + ")";

        // AUDIT.md §H12 / FIXPLAN E4: safe-math wrappers prefixed from the
        // generated prelude (see CodegenGlsl::generateFile).
        if (node.op == "sqrt")
            return namePrefix + "safeSqrt(" + arg + ")";
        if (node.op == "log")
            return namePrefix + "safeLog(" + arg + ")";

        // Bare GLSL built-ins that need no domain guards.
        static const std::unordered_set<std::string> kBuiltins = {
            "sin", "cos", "abs", "exp", "floor", "ceil"
        };
        if (kBuiltins.count(node.op) == 0)
        {
            throw std::runtime_error(
                "CodegenGlsl: unknown unary op '" + node.op +
                "' — not in allowlist (AUDIT.md §H11)");
        }
        return node.op + "(" + arg + ")";
    }

    case ExprNodeType::CONDITIONAL:
    {
        node.requireChildren(3, "CONDITIONAL");
        std::string cond = emitExpression(*node.children[0], coefficients, namePrefix);
        std::string thenExpr = emitExpression(*node.children[1], coefficients, namePrefix);
        std::string elseExpr = emitExpression(*node.children[2], coefficients, namePrefix);
        return "(" + cond + " != 0.0 ? " + thenExpr + " : " + elseExpr + ")";
    }
    }

    return "0.0";
}

// ---------------------------------------------------------------------------
// Function generation
// ---------------------------------------------------------------------------

std::string CodegenGlsl::generateFunction(const FormulaDefinition& formula,
                                            QualityTier tier,
                                            const std::string& namePrefix)
{
    const ExprNode* expr = formula.getExpression(tier);
    if (!expr)
        return "// No expression for formula: " + formula.name + "\n";

    formula.requireDeclaredVariables(*expr, formula.coefficients);

    std::ostringstream out;

    // Provenance comment (3D_E-0012): name — description, then source + R².
    // Always on so a generated shader self-documents which formula and fit
    // produced it. Free-text fields are CR/LF-sanitised so they cannot break
    // out of the `//` comment into emitted code.
    out << "// " << sanitizeComment(formula.name) << " — "
        << sanitizeComment(formula.description) << "\n";
    if (!formula.source.empty())
    {
        out << "// source: " << sanitizeComment(formula.source)
            << "   R²: " << formatAccuracy(formula.accuracy) << "\n";
    }

    // Function signature
    std::string funcName = namePrefix + toGlslFunctionName(formula.name);
    std::string retType = toGlslType(formula.output.type);
    out << retType << " " << funcName << "(";

    bool first = true;
    for (const auto& input : formula.inputs)
    {
        if (!first)
            out << ", ";
        out << toGlslType(input.type) << " " << input.name;
        first = false;
    }
    out << ")\n{\n";

    // Function body
    std::string body = emitExpression(*expr, formula.coefficients, namePrefix);
    out << "    return " << body << ";\n";
    out << "}\n";

    return out.str();
}

std::string CodegenGlsl::generateFile(const std::vector<const FormulaDefinition*>& formulas,
                                       QualityTier tier,
                                       const std::string& fileBanner,
                                       const std::string& namePrefix)
{
    std::ostringstream out;

    out << "// Generated formula functions — DO NOT EDIT.\n";
    out << "// Generated by FormulaCompiler from the Vestige formula library.\n";
    // Optional provenance banner (tool version + source-library hash),
    // composed by the --export-glsl verb (tools layer).
    if (!fileBanner.empty())
        out << fileBanner;
    out << "\n";

    // AUDIT H12 / M11: prelude defines the safe-math helpers matching engine/formula/safe_math.h so the emitted shader produces
    // identical output to the tree-walking evaluator the LM fitter uses.
    //
    // The prelude and every function sit in their own #ifndef guard, so a
    // shader may include the combined file and single-formula files together
    // (or one file twice) without redefining anything. Per-function rather
    // than per-file guards, because the single-formula files repeat both.
    // A function name has no '_' but a possible leading one. That one joins
    // onto its own marker, so a guard never forms a reserved '__' and "_foo"
    // never shares the guard of "foo".
    // The prefix goes in front of both guard kinds, so another export's
    // guards (another prefix, or none) never hide this one's code.
    const std::string preludeGuard = namePrefix + "VESTIGE_FORMULA_PRELUDE";
    out << "#ifndef " << preludeGuard << "\n#define " << preludeGuard << "\n";
    out << safeMathPrelude(namePrefix) << "#endif\n\n";

    // Function name -> the formula that made it.
    std::map<std::string, std::string> madeBy;
    for (const auto* formula : formulas)
    {
        if (!formula)
            continue;
        const std::string function = toGlslFunctionName(formula->name);
        const auto [earlier, isNew] = madeBy.emplace(function, formula->name);
        if (!isNew)
        {
            // Both would have the same guard, which would hide this one.
            throw std::runtime_error("CodegenGlsl: formulas '" + earlier->second
                                     + "' and '" + formula->name
                                     + "' both make the function name '" + function + "'");
        }
        const bool leadingUnderscore = !function.empty() && function[0] == '_';
        const std::string guard = namePrefix + "VESTIGE_FORMULA_FN"
            + (leadingUnderscore ? "_LEADING" : "_") + function;
        out << "#ifndef " << guard << "\n#define " << guard << "\n";
        out << generateFunction(*formula, tier, namePrefix);
        out << "#endif\n\n";
    }

    return out.str();
}

std::string CodegenGlsl::generateSnippet(const FormulaDefinition& formula,
                                         const std::map<std::string, float>& coefficients,
                                         QualityTier tier)
{
    const ExprNode* expr = formula.getExpression(tier);
    if (!expr)
        return {};

    std::ostringstream out;
    out << "// " << sanitizeComment(formula.description) << "\n";
    out << "// Coefficients:";
    for (const auto& [name, value] : coefficients)
        out << " " << name << "=" << value;
    out << "\n";

    // '/', sqrt, log, pow and mod are emitted as the safe-math helpers, so the
    // snippet carries their definitions, under the guard generateFile uses.
    out << "#ifndef VESTIGE_FORMULA_PRELUDE\n#define VESTIGE_FORMULA_PRELUDE\n"
        << SafeMath::glslPrelude() << "#endif\n";

    out << toGlslType(formula.output.type) << " "
        << toGlslFunctionName(formula.name) << "(";
    bool first = true;
    for (const auto& input : formula.inputs)
    {
        if (!first)
            out << ", ";
        out << toGlslType(input.type) << " " << input.name;
        first = false;
    }
    out << ")\n{\n    return " << emitExpression(*expr, coefficients) << ";\n}\n";
    return out.str();
}

std::string CodegenGlsl::safeMathPrelude()
{
    return SafeMath::glslPrelude();
}

std::string CodegenGlsl::safeMathPrelude(const std::string& namePrefix)
{
    std::string text = SafeMath::glslPrelude();
    if (namePrefix.empty())
        return text;
    // Each name is followed by '(' at its definition and at every call, and
    // no name is a prefix of another, so this touches exactly those sites.
    for (const char* name : {"safeDiv(", "safeSqrt(", "safeLog(", "safePow(",
                             "safeMod("})
    {
        const std::string needle = name;
        for (size_t at = text.find(needle); at != std::string::npos;
             at = text.find(needle, at + namePrefix.size() + needle.size()))
        {
            text.insert(at, namePrefix);
        }
    }
    return text;
}

// ---------------------------------------------------------------------------
// Name conversion: snake_case -> camelCase (same logic as C++)
// ---------------------------------------------------------------------------

std::string CodegenGlsl::toGlslFunctionName(const std::string& formulaName)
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

std::string CodegenGlsl::toGlslType(FormulaValueType type)
{
    switch (type)
    {
    case FormulaValueType::FLOAT: return "float";
    case FormulaValueType::VEC2:  return "vec2";
    case FormulaValueType::VEC3:  return "vec3";
    case FormulaValueType::VEC4:  return "vec4";
    }
    return "float";
}

// ---------------------------------------------------------------------------
// Float literal formatting (no 'f' suffix for GLSL)
// ---------------------------------------------------------------------------

std::string CodegenGlsl::floatLiteral(float val)
{
    if (std::isnan(val))
        return "(0.0 / 0.0)";
    if (std::isinf(val))
        return val > 0 ? "(1.0 / 0.0)" : "(-1.0 / 0.0)";

    // Scientific notation for very small or very large values.
    const bool scientific =
        val != 0.0f && (std::abs(val) < 0.001f || std::abs(val) >= 1e7f);

    // Print the fewest digits that read back as val, so the generated code
    // computes with the coefficient that was fitted. Nine significant digits
    // always do for a float; scientific precision counts the digits after
    // the first, so eight there.
    std::string s;
    const int enough = scientific ? 8 : 9;
    for (int precision = scientific ? 6 : 8; precision <= enough; ++precision)
    {
        std::ostringstream oss;
        if (scientific)
        {
            oss << std::scientific;
        }
        oss << std::setprecision(precision) << val;
        s = oss.str();
        if (std::strtof(s.c_str(), nullptr) == val)
        {
            break;
        }
    }

    // Ensure there's a decimal point (GLSL requires it for float literals)
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos)
    {
        s += ".0";
    }
    return s;
}

} // namespace Vestige
