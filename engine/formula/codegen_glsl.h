// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file codegen_glsl.h
/// @brief GLSL code generator for the Formula Pipeline.
///
/// Walks expression trees and emits GLSL function snippets that can be
/// injected into shader programs. Generated code compiles into the shader
/// program with zero runtime overhead.
#pragma once

#include "formula/formula.h"

#include <string>
#include <vector>

namespace Vestige
{

/// @brief Generates GLSL function snippets from FormulaDefinition expression trees.
///
/// Usage:
///   auto code = CodegenGlsl::generateFunction(formula);
///   auto file = CodegenGlsl::generateFile(formulas);
class CodegenGlsl
{
public:
    /// @brief Generate a single GLSL function from a formula.
    /// @param formula The formula definition.
    /// @param tier Quality tier to generate (falls back to FULL).
    /// @param namePrefix Written before the function's name and every
    ///        safe-math call (see generateFile).
    /// @return GLSL function source code as a string.
    /// @throws std::runtime_error if the expression is malformed or uses a
    ///         variable that is neither an input nor a coefficient.
    static std::string generateFunction(const FormulaDefinition& formula,
                                         QualityTier tier = QualityTier::FULL,
                                         const std::string& namePrefix = "");

    /// @brief Generate a complete GLSL include file with all formulas.
    /// @param formulas Pointers to formula definitions.
    /// @param tier Quality tier to generate.
    /// @param fileBanner Optional extra banner lines emitted after the
    ///        "DO NOT EDIT" header (each line must already be a GLSL `//`
    ///        comment and newline-terminated). The codegen layer cannot know
    ///        the Workbench tool version or the source-library hash — those are
    ///        tools-layer facts — so the `--export-glsl` verb composes the
    ///        provenance banner and passes it in here.
    /// @param namePrefix Written before every function name, every safe-math
    ///        function and call, and both kinds of include guard, so two
    ///        exports with different prefixes compile in one shader. Empty
    ///        gives the unprefixed text. The caller validates it.
    /// @return Complete GLSL file content.
    /// @throws std::runtime_error as generateFunction does, and if two
    ///         formulas make the same function name ("foo_bar" and "fooBar").
    static std::string generateFile(const std::vector<const FormulaDefinition*>& formulas,
                                     QualityTier tier = QualityTier::FULL,
                                     const std::string& fileBanner = "",
                                     const std::string& namePrefix = "");

    /// @brief Generate one formula as text that compiles when pasted into a
    ///        shader on its own: the safe-math prelude (guarded, so two
    ///        pasted snippets do not redefine it), then the function.
    /// @param formula The formula definition.
    /// @param coefficients Coefficient values to inline, in place of the
    ///        formula's own (the Workbench passes its fitted ones).
    /// @param tier Quality tier to generate.
    /// @return The snippet, or an empty string when the formula has no
    ///         expression for @a tier.
    /// @throws std::runtime_error if the expression is malformed or uses a
    ///         variable that is neither an input nor in @a coefficients.
    static std::string generateSnippet(const FormulaDefinition& formula,
                                       const std::map<std::string, float>& coefficients,
                                       QualityTier tier = QualityTier::FULL);

    /// @brief Emit a GLSL expression string from an expression node.
    /// @param node The expression tree root.
    /// @param coefficients Named coefficients to inline.
    /// @param namePrefix Written before each safe-math call.
    /// @return GLSL expression string.
    static std::string emitExpression(const ExprNode& node,
                                      const std::map<std::string, float>& coefficients,
                                      const std::string& namePrefix = "");

    /// @brief Convert a snake_case formula name to a camelCase GLSL function name.
    static std::string toGlslFunctionName(const std::string& formulaName);

    /// @brief Convert FormulaValueType to GLSL type string.
    static std::string toGlslType(FormulaValueType type);

    /// @brief Format a float value as a GLSL literal (no 'f' suffix).
    static std::string floatLiteral(float val);

    /// @brief GLSL prelude defining the helpers of safe_math.h.
    ///
    /// Prepended automatically by generateFile(). Exposed publicly so
    /// ad-hoc callers (tests, tools) that splice an individual emitted
    /// function into a larger shader can include the same prelude and
    /// keep evaluator/GLSL semantics aligned.
    static std::string safeMathPrelude();

    /// @brief safeMathPrelude() with @a namePrefix before each function name.
    static std::string safeMathPrelude(const std::string& namePrefix);
};

} // namespace Vestige
