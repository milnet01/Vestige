// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "workbench_fit_options.h"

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
    return result.maxError <= limit;
}

std::vector<DataPoint> sampleReferenceFormula(const FormulaLibrary& library,
                                              const std::string& referenceFormula,
                                              const std::map<std::string, InputSweep>& sweeps)
{
    if (library.findByName(referenceFormula) == nullptr)
    {
        return {};
    }
    ReferenceCase sampling;
    sampling.formula_name = referenceFormula;
    sampling.reference_formula = referenceFormula;
    sampling.input_sweep = sweeps;
    return synthesizeDataset(sampling, library);
}

}  // namespace Vestige
