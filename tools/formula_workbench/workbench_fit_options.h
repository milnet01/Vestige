// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT
#pragma once

#include "formula/curve_fitter.h"
#include "formula/formula_library.h"
#include "reference_harness.h"

#include <map>
#include <string>
#include <vector>

namespace Vestige
{

/// @file workbench_fit_options.h
/// @brief The Workbench 1.17.0 fitting options and the cross-formula fit
///        (3D_E-S0004), as the "Fitting Controls" and "Data Editor" windows use
///        them (3D_E-1065). Pure functions: no ImGui, so tests reach them.

/// @brief Weights the samples whose @c variable lies in [from, to] by @c weight
///        and every other sample by 1. Weighted least squares, so the fit
///        favours that region (forward scatter in a phase function, highlights
///        in a tonemap curve).
struct FitEmphasis
{
    bool enabled = false;
    std::string variable;
    float from = 0.0f;
    float to = 1.0f;
    float weight = 4.0f;
};

/// @brief Per-sample weights for @p data, parallel to it. Empty when emphasis is
///        off, names no variable, or has a non-positive weight.
std::vector<float> buildEmphasisWeights(const std::vector<DataPoint>& data,
                                        const FitEmphasis& emphasis);

/// @brief `CurveFitter::fitWeighted` with the emphasis weights, or the plain
///        `CurveFitter::fit` when emphasis builds none.
FitResult fitWithEmphasis(const FormulaDefinition& formula,
                          const std::vector<DataPoint>& data,
                          const std::map<std::string, float>& initialCoeffs,
                          QualityTier tier, const FitConfig& config,
                          const FitEmphasis& emphasis);

/// @brief True when the fit was scored and its worst absolute residual stays within @p limit (the
///        reference cases' `max_abs_error_max`, for a rendering formula whose
///        visible fault is the worst error rather than the mean).
bool maxErrorWithinLimit(const FitResult& result, float limit);

/// @brief The value one input keeps while a curve is drawn over another.
struct HeldInput
{
    std::string name;
    float value = 0.0f;
    bool varies = false;  ///< The data holds other values too: only some points lie on the curve.
};

/// @brief What the inputs of @p formula other than @p plotVariable keep, so the
///        curve passes where the data was taken: the value every row has, else
///        the middle one of the rows' values. The formula's default for an input
///        no row gives.
std::vector<HeldInput> heldInputsForCurve(const FormulaDefinition& formula,
                                          const std::vector<DataPoint>& data,
                                          const std::string& plotVariable);

/// @brief The held inputs in words, "t = 2, depth = 3 (middle of its values)";
///        empty when there are none.
std::string describeHeldInputs(const std::vector<HeldInput>& inputs);

/// @brief Samples the curve of @p referenceFormula (library defaults for its
///        coefficients) over @p sweeps, a min/max/step or min/max/count range per
///        input, so another formula can be fitted to it. Empty when the library
///        lacks the formula. @p cutShort is as in synthesizeDataset.
std::vector<DataPoint> sampleReferenceFormula(const FormulaLibrary& library,
                                              const std::string& referenceFormula,
                                              const std::map<std::string, InputSweep>& sweeps,
                                              std::string* cutShort = nullptr);

}  // namespace Vestige
