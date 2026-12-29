// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "workbench_fit_options.h"

#include "fit_diagnostics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Vestige
{

std::vector<float> buildEmphasisWeights(const std::vector<DataPoint>& data,
                                        const FitEmphasis& emphasis)
{
    if (!emphasis.enabled || emphasis.variable.empty() || !(emphasis.weight > 0.0f))
    {
        return {};
    }
    std::vector<float> weights(data.size(), 1.0f);
    for (size_t i = 0; i < data.size(); ++i)
    {
        const auto it = data[i].variables.find(emphasis.variable);
        if (it != data[i].variables.end() && it->second >= emphasis.from
            && it->second <= emphasis.to)
        {
            weights[i] = emphasis.weight;
        }
    }
    return weights;
}

FitResult fitWithEmphasis(const FormulaDefinition& formula,
                          const std::vector<DataPoint>& data,
                          const std::map<std::string, float>& initialCoeffs,
                          QualityTier tier, const FitConfig& config,
                          const FitEmphasis& emphasis)
{
    const std::vector<float> weights = buildEmphasisWeights(data, emphasis);
    if (weights.empty())
    {
        return CurveFitter::fit(formula, data, initialCoeffs, tier, config);
    }
    return CurveFitter::fitWeighted(formula, data, weights, initialCoeffs, tier, config);
}

bool maxErrorWithinLimit(const FitResult& result, float limit)
{
    return hasFitNumbers(result) && result.maxError <= limit;
}

std::vector<HeldInput> heldInputsForCurve(const FormulaDefinition& formula,
                                          const std::vector<DataPoint>& data,
                                          const std::string& plotVariable)
{
    std::vector<HeldInput> held;
    for (const FormulaInput& input : formula.inputs)
    {
        if (input.type != FormulaValueType::FLOAT || input.name == plotVariable)
            continue;
        std::vector<float> values;
        for (const DataPoint& point : data)
        {
            const auto it = point.variables.find(input.name);
            if (it != point.variables.end() && std::isfinite(it->second))
                values.push_back(it->second);
        }
        if (values.empty())
        {
            held.push_back({input.name, input.defaultValue, false});
            continue;
        }
        const auto [least, most] = std::minmax_element(values.begin(), values.end());
        const bool varies = *least != *most;
        const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
        std::nth_element(values.begin(), middle, values.end());
        held.push_back({input.name, *middle, varies});
    }
    return held;
}

std::string describeHeldInputs(const std::vector<HeldInput>& inputs)
{
    std::string text;
    for (const HeldInput& input : inputs)
    {
        char value[32];
        std::snprintf(value, sizeof(value), "%.4g", static_cast<double>(input.value));
        text += (text.empty() ? "" : ", ") + input.name + " = " + value;
        if (input.varies)
            text += " (middle of its values)";
    }
    return text;
}

std::vector<DataPoint> sampleReferenceFormula(const FormulaLibrary& library,
                                              const std::string& referenceFormula,
                                              const std::map<std::string, InputSweep>& sweeps,
                                              std::string* cutShort)
{
    if (library.findByName(referenceFormula) == nullptr)
    {
        return {};
    }
    ReferenceCase sampling;
    sampling.formula_name = referenceFormula;
    sampling.reference_formula = referenceFormula;
    sampling.input_sweep = sweeps;
    return synthesizeDataset(sampling, library, cutShort);
}

}  // namespace Vestige
