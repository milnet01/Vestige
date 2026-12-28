// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file formula.cpp
/// @brief FormulaDefinition implementation with JSON serialization.
#include "formula/formula.h"
#include "utils/json_number.h"

#include <algorithm>
#include <stdexcept>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Enum string conversion
// ---------------------------------------------------------------------------

const char* qualityTierToString(QualityTier tier)
{
    switch (tier)
    {
    case QualityTier::FULL:        return "full";
    case QualityTier::APPROXIMATE: return "approximate";
    case QualityTier::LUT:         return "lut";
    }
    return "full";
}

std::optional<QualityTier> parseQualityTier(const std::string& str)
{
    if (str == "full")        return QualityTier::FULL;
    if (str == "approximate") return QualityTier::APPROXIMATE;
    if (str == "lut")         return QualityTier::LUT;
    return std::nullopt;
}

QualityTier qualityTierFromString(const std::string& str)
{
    return parseQualityTier(str).value_or(QualityTier::FULL);
}

const char* formulaValueTypeToString(FormulaValueType type)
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

FormulaValueType formulaValueTypeFromString(const std::string& str)
{
    if (str == "vec2") return FormulaValueType::VEC2;
    if (str == "vec3") return FormulaValueType::VEC3;
    if (str == "vec4") return FormulaValueType::VEC4;
    return FormulaValueType::FLOAT;
}

// ---------------------------------------------------------------------------
// FormulaDefinition
// ---------------------------------------------------------------------------

FormulaDefinition FormulaDefinition::clone() const
{
    FormulaDefinition copy;
    copy.name = name;
    copy.category = category;
    copy.description = description;
    copy.inputs = inputs;
    copy.output = output;
    copy.coefficients = coefficients;
    copy.source = source;
    copy.accuracy = accuracy;

    for (const auto& [tier, expr] : expressions)
    {
        if (expr)
        {
            copy.expressions[tier] = expr->clone();
        }
    }

    return copy;
}

bool FormulaDefinition::hasTier(QualityTier tier) const
{
    return expressions.count(tier) > 0;
}

const ExprNode* FormulaDefinition::getExpression(QualityTier tier) const
{
    auto it = expressions.find(tier);
    if (it != expressions.end() && it->second)
    {
        return it->second.get();
    }

    // Fall back to FULL
    if (tier != QualityTier::FULL)
    {
        it = expressions.find(QualityTier::FULL);
        if (it != expressions.end() && it->second)
        {
            return it->second.get();
        }
    }

    return nullptr;
}

bool FormulaDefinition::hasInput(const std::string& inputName) const
{
    return std::any_of(inputs.begin(), inputs.end(),
        [&inputName](const FormulaInput& input) { return input.name == inputName; });
}

void FormulaDefinition::requireDeclaredVariables(
    const ExprNode& expr, const std::map<std::string, float>& coefficientValues) const
{
    std::vector<std::string> used;
    expr.collectVariables(used);
    for (const std::string& variable : used)
    {
        if (!hasInput(variable) && coefficientValues.count(variable) == 0)
        {
            throw std::runtime_error("undefined variable '" + variable
                                     + "' in formula '" + name + "'");
        }
    }
}

// ---------------------------------------------------------------------------
// JSON serialization
// ---------------------------------------------------------------------------

nlohmann::json FormulaDefinition::toJson() const
{
    nlohmann::json j;
    j["name"] = name;
    j["category"] = category;
    j["description"] = description;

    // Inputs
    nlohmann::json inputsArr = nlohmann::json::array();
    for (const auto& inp : inputs)
    {
        nlohmann::json ij;
        ij["name"] = inp.name;
        ij["type"] = formulaValueTypeToString(inp.type);
        if (!inp.unit.empty())
        {
            ij["unit"] = inp.unit;
        }
        if (inp.defaultValue != 0.0f)
        {
            ij["default"] = inp.defaultValue;
        }
        inputsArr.push_back(ij);
    }
    j["inputs"] = inputsArr;

    // Output
    nlohmann::json oj;
    oj["type"] = formulaValueTypeToString(output.type);
    if (!output.unit.empty())
    {
        oj["unit"] = output.unit;
    }
    j["output"] = oj;

    // Expressions per tier
    for (const auto& [tier, expr] : expressions)
    {
        if (expr)
        {
            j["expressions"][qualityTierToString(tier)] = expr->toJson();
        }
    }

    // Coefficients
    if (!coefficients.empty())
    {
        j["coefficients"] = coefficients;
    }

    if (!source.empty())
    {
        j["source"] = source;
    }
    if (accuracy < 1.0f)
    {
        j["accuracy"] = accuracy;
    }

    return j;
}

FormulaDefinition FormulaDefinition::fromJson(const nlohmann::json& j)
{
    FormulaDefinition def;
    def.name = j.value("name", "");
    def.category = j.value("category", "");
    def.description = j.value("description", "");

    // AUDIT.md §H11 (codegen-injection hardening), extended to FormulaDefinition
    // metadata: name and input names splice verbatim into generated GLSL
    // identifiers (toGlslFunctionName / parameter list) and the name also forms
    // the --export-glsl output filename. Validate them here — the same layer and
    // the same rule already applied to ExprNode — so every load path rejects a
    // hostile name before it can inject tokens or traverse out of the export dir.
    // Empty formula name is left to the downstream skip in loadFromJson.
    if (!def.name.empty() && !ExprNode::isValidVariableName(def.name))
    {
        throw std::runtime_error(
            "FormulaDefinition: invalid formula name '" + def.name +
            "' — must match [A-Za-z_][A-Za-z0-9_]* (AUDIT.md §H11; prevents "
            "GLSL-identifier injection and export-path traversal)");
    }

    // Inputs
    if (j.contains("inputs") && j["inputs"].is_array())
    {
        for (const auto& ij : j["inputs"])
        {
            FormulaInput inp;
            inp.name = ij.value("name", "");
            if (!ExprNode::isValidVariableName(inp.name))
            {
                throw std::runtime_error(
                    "FormulaDefinition: invalid input name '" + inp.name +
                    "' in formula '" + def.name + "' — must match "
                    "[A-Za-z_][A-Za-z0-9_]* (AUDIT.md §H11)");
            }
            inp.type = formulaValueTypeFromString(ij.value("type", "float"));
            inp.unit = ij.value("unit", "");
            inp.defaultValue = ij.value("default", 0.0f);
            def.inputs.push_back(inp);
        }
    }

    // Output
    if (j.contains("output") && j["output"].is_object())
    {
        def.output.type = formulaValueTypeFromString(j["output"].value("type", "float"));
        def.output.unit = j["output"].value("unit", "");
    }

    // Expressions — support both "expression" (single) and "expressions" (per-tier)
    if (j.contains("expressions") && j["expressions"].is_object())
    {
        for (const auto& [key, val] : j["expressions"].items())
        {
            // A misspelt tier must not stand in for FULL: it would replace
            // the formula's main expression.
            const std::optional<QualityTier> tier = parseQualityTier(key);
            if (!tier)
            {
                throw std::runtime_error(
                    "FormulaDefinition::fromJson: unknown quality tier '" + key
                    + "' in formula '" + def.name + "' (expected full, approximate or lut)");
            }
            def.expressions[*tier] = ExprNode::fromJson(val);
        }
    }
    else if (j.contains("expression"))
    {
        // Single expression defaults to FULL tier
        def.expressions[QualityTier::FULL] = ExprNode::fromJson(j["expression"]);
    }

    // Coefficients
    if (j.contains("coefficients") && j["coefficients"].is_object())
    {
        for (const auto& [key, val] : j["coefficients"].items())
        {
            float coefficient = 0.0f;
            if (!JsonNumber::toFloat(val, coefficient))
            {
                throw std::runtime_error("FormulaDefinition::fromJson: coefficient '" + key
                                         + "' is not a usable number");
            }
            // The evaluator would read the input and the generated code the
            // coefficient, so the export would not be what was fitted.
            if (def.hasInput(key))
            {
                throw std::runtime_error("FormulaDefinition::fromJson: coefficient '" + key
                                         + "' has the name of an input in formula '"
                                         + def.name + "'");
            }
            def.coefficients[key] = coefficient;
        }
    }

    def.source = j.value("source", "");
    def.accuracy = JsonNumber::valueOr(j, "accuracy", 1.0f);

    return def;
}

} // namespace Vestige
