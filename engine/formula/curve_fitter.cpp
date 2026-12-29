// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file curve_fitter.cpp
/// @brief Levenberg-Marquardt curve fitter implementation.
#include "formula/curve_fitter.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{

/// The sum of squared residuals that float rounding alone can leave. The data
/// and the prediction are floats, so a fit this close cannot be told from an
/// exact one. Four roundings are allowed for: the data and a few operations.
double roundingError(double sumSqObserved)
{
    constexpr double RELATIVE = 4.0 * static_cast<double>(std::numeric_limits<float>::epsilon());
    return RELATIVE * RELATIVE * sumSqObserved;
}

} // namespace

void CurveFitter::computeResiduals(const ExprNode& expr,
                                   const std::vector<DataPoint>& data,
                                   const std::vector<std::string>& coeffNames,
                                   const std::vector<float>& coeffValues,
                                   std::vector<float>& residuals)
{
    ExpressionEvaluator eval;
    std::unordered_map<std::string, float> coeffMap;
    for (size_t i = 0; i < coeffNames.size(); ++i)
        coeffMap[coeffNames[i]] = coeffValues[i];

    residuals.resize(data.size());
    for (size_t i = 0; i < data.size(); ++i)
    {
        float predicted = eval.evaluate(expr, data[i].variables, coeffMap);
        residuals[i] = predicted - data[i].observed;
    }
}

void CurveFitter::computeJacobian(const ExprNode& expr,
                                  const std::vector<DataPoint>& data,
                                  const std::vector<std::string>& coeffNames,
                                  const std::vector<float>& coeffValues,
                                  float step,
                                  std::vector<float>& jacobian)
{
    size_t M = data.size();
    size_t N = coeffNames.size();
    jacobian.resize(M * N);

    // The finite-difference step actually used for each coefficient (relative,
    // see below), needed again when dividing the difference.
    std::vector<float> perCoeffStep(N, step);

    ExpressionEvaluator eval;

    for (size_t j = 0; j < N; ++j)
    {
        // Build coefficient maps for c_j + h and c_j - h
        std::unordered_map<std::string, float> mapPlus, mapMinus;
        for (size_t k = 0; k < N; ++k)
        {
            float val = coeffValues[k];
            if (k == j)
            {
                // An absolute step is below the ULP of any float above ~330,
                // so `val + step == val` exactly: both evaluations return the
                // same number, the Jacobian column is all zeros, gradNorm is
                // 0, the gradientThreshold test fires on iteration 0, and the
                // fitter reports "Converged" after 0 iterations with the
                // UNMODIFIED seed coefficients. The shipped
                // aggregate_event_rate template (400 / 300 / 2200) underflowed
                // on all three of its coefficients.
                //
                // Fall back to a relative step ONLY where the absolute one
                // genuinely underflows. A blanket relative step also changes
                // well-conditioned fits, which regressed
                // CurveFitter.FitLinearTwoCoeffs and
                // WeightedFitConvergesToWeightedOptimumOnSkewedData (both
                // "lambda exceeded maximum") -- so this keeps the existing
                // behaviour everywhere it already worked.
                float h = step;
                if (val + h == val || val - h == val)
                {
                    h = std::fmax(std::fabs(val) * step, step);
                }
                mapPlus[coeffNames[k]] = val + h;
                mapMinus[coeffNames[k]] = val - h;
                perCoeffStep[j] = h;
            }
            else
            {
                mapPlus[coeffNames[k]] = val;
                mapMinus[coeffNames[k]] = val;
            }
        }

        for (size_t i = 0; i < M; ++i)
        {
            float fPlus = eval.evaluate(expr, data[i].variables, mapPlus);
            float fMinus = eval.evaluate(expr, data[i].variables, mapMinus);
            jacobian[i * N + j] = (fPlus - fMinus) / (2.0f * perCoeffStep[j]);
        }
    }
}

bool CurveFitter::solveLinearSystem(std::vector<float> A, std::vector<float> b,
                                    int n, std::vector<float>& x)
{
    // Gaussian elimination with partial pivoting
    x.resize(static_cast<size_t>(n));

    for (int col = 0; col < n; ++col)
    {
        // Find pivot
        int pivotRow = col;
        float pivotVal = std::abs(A[static_cast<size_t>(col) * static_cast<size_t>(n)
                                    + static_cast<size_t>(col)]);
        for (int row = col + 1; row < n; ++row)
        {
            float val = std::abs(A[static_cast<size_t>(row) * static_cast<size_t>(n)
                                   + static_cast<size_t>(col)]);
            if (val > pivotVal)
            {
                pivotRow = row;
                pivotVal = val;
            }
        }

        if (pivotVal < 1e-15f)
            return false;  // Singular matrix

        // Swap rows
        if (pivotRow != col)
        {
            for (int k = 0; k < n; ++k)
            {
                std::swap(A[static_cast<size_t>(col) * static_cast<size_t>(n)
                            + static_cast<size_t>(k)],
                          A[static_cast<size_t>(pivotRow) * static_cast<size_t>(n)
                            + static_cast<size_t>(k)]);
            }
            std::swap(b[static_cast<size_t>(col)], b[static_cast<size_t>(pivotRow)]);
        }

        // Eliminate below
        float diag = A[static_cast<size_t>(col) * static_cast<size_t>(n)
                       + static_cast<size_t>(col)];
        for (int row = col + 1; row < n; ++row)
        {
            float factor = A[static_cast<size_t>(row) * static_cast<size_t>(n)
                             + static_cast<size_t>(col)] / diag;
            for (int k = col; k < n; ++k)
            {
                A[static_cast<size_t>(row) * static_cast<size_t>(n)
                  + static_cast<size_t>(k)] -=
                    factor * A[static_cast<size_t>(col) * static_cast<size_t>(n)
                               + static_cast<size_t>(k)];
            }
            b[static_cast<size_t>(row)] -= factor * b[static_cast<size_t>(col)];
        }
    }

    // Back-substitution
    for (int row = n - 1; row >= 0; --row)
    {
        float sum = b[static_cast<size_t>(row)];
        for (int k = row + 1; k < n; ++k)
        {
            sum -= A[static_cast<size_t>(row) * static_cast<size_t>(n)
                     + static_cast<size_t>(k)] * x[static_cast<size_t>(k)];
        }
        float diag = A[static_cast<size_t>(row) * static_cast<size_t>(n)
                       + static_cast<size_t>(row)];
        if (std::abs(diag) < 1e-15f)
            return false;
        x[static_cast<size_t>(row)] = sum / diag;
    }

    return true;
}

double CurveFitter::computeStatistics(const ExprNode& expr,
                                      const std::vector<DataPoint>& data,
                                      const std::vector<std::string>& coeffNames,
                                      const std::vector<float>& coeffValues,
                                      FitResult& result)
{
    std::vector<float> residuals;
    computeResiduals(expr, data, coeffNames, coeffValues, residuals);
    const size_t M = data.size();

    // RMSE, max error, and r² accumulators use double precision — matches
    // the workbench v1.3.0 fix; single-precision accumulation over large
    // datasets loses low-order bits.
    double sumSqResid = 0.0;
    float maxErr = 0.0f;
    for (size_t i = 0; i < M; ++i)
    {
        sumSqResid += static_cast<double>(residuals[i])
                    * static_cast<double>(residuals[i]);
        maxErr = std::max(maxErr, std::abs(residuals[i]));
    }
    result.rmse = static_cast<float>(
        std::sqrt(sumSqResid / static_cast<double>(M)));
    result.maxError = maxErr;

    // R-squared: 1 - SS_res / SS_tot
    double mean = 0.0;
    for (const auto& dp : data)
        mean += static_cast<double>(dp.observed);
    mean /= static_cast<double>(M);

    double ssTot = 0.0;
    double sumSqObserved = 0.0;
    for (const auto& dp : data)
    {
        const double observed = static_cast<double>(dp.observed);
        ssTot += (observed - mean) * (observed - mean);
        sumSqObserved += observed * observed;
    }

    if (hasSpread(ssTot, sumSqObserved))
        result.rSquared = static_cast<float>(1.0 - sumSqResid / ssTot);
    else
        result.rSquared = (sumSqResid <= roundingError(sumSqObserved)) ? 1.0f : 0.0f;

    return sumSqResid;
}

bool CurveFitter::rescore(const FormulaDefinition& formula,
                          const std::vector<DataPoint>& data,
                          FitResult& result,
                          QualityTier tier)
{
    const ExprNode* expr = formula.getExpression(tier);
    if (!expr || data.empty())
        return false;

    std::vector<std::string> coeffNames;
    std::vector<float> coeffValues;
    for (const auto& [name, val] : result.coefficients)
    {
        coeffNames.push_back(name);
        coeffValues.push_back(val);
    }
    result.finalError = static_cast<float>(
        computeStatistics(*expr, data, coeffNames, coeffValues, result));
    return true;
}

// ---------------------------------------------------------------------------
// Main fit routine
// ---------------------------------------------------------------------------

FitResult CurveFitter::fit(const FormulaDefinition& formula,
                           const std::vector<DataPoint>& data,
                           const std::map<std::string, float>& initialCoeffs,
                           QualityTier tier,
                           const FitConfig& config)
{
    // Uniform-weight path — delegates to the weighted implementation
    // with an empty weight vector so there's a single LM loop to
    // maintain. Kept as a separate entry point for callers that
    // don't care about weighting.
    return fitWeighted(formula, data, {}, initialCoeffs, tier, config);
}

FitResult CurveFitter::fitWeighted(const FormulaDefinition& formula,
                                   const std::vector<DataPoint>& data,
                                   const std::vector<float>& weights,
                                   const std::map<std::string, float>& initialCoeffs,
                                   QualityTier tier,
                                   const FitConfig& config)
{
    try
    {
        return runLevenbergMarquardt(formula, data, weights, initialCoeffs, tier, config);
    }
    catch (const std::runtime_error& e)
    {
        FitResult notFitted;
        notFitted.statusMessage = e.what();
        return notFitted;
    }
}

FitResult CurveFitter::runLevenbergMarquardt(const FormulaDefinition& formula,
                                             const std::vector<DataPoint>& data,
                                             const std::vector<float>& weights,
                                             const std::map<std::string, float>& initialCoeffs,
                                             QualityTier tier,
                                             const FitConfig& config)
{
    FitResult result;

    // Weights vector must either be empty (uniform) or match data
    // length. A size mismatch is almost always a caller bug — fall
    // back to uniform rather than silently discarding samples.
    const bool weighted = !weights.empty() && weights.size() == data.size();

    // Validate inputs
    const ExprNode* expr = formula.getExpression(tier);
    if (!expr)
    {
        result.statusMessage = "No expression for requested quality tier";
        return result;
    }

    if (data.empty())
    {
        result.statusMessage = "No data points provided";
        return result;
    }

    if (initialCoeffs.empty())
    {
        result.statusMessage = "No coefficients to fit";
        return result;
    }

    size_t M = data.size();
    size_t N = initialCoeffs.size();

    if (M < N)
    {
        result.statusMessage = "Insufficient data: need at least as many points as coefficients";
        return result;
    }

    // Extract coefficient names and initial values in deterministic order
    std::vector<std::string> coeffNames;
    std::vector<float> coeffValues;
    coeffNames.reserve(N);
    coeffValues.reserve(N);
    for (const auto& [name, val] : initialCoeffs)
    {
        coeffNames.push_back(name);
        coeffValues.push_back(val);
    }

    // Compute initial residuals
    std::vector<float> residuals;
    computeResiduals(*expr, data, coeffNames, coeffValues, residuals);

    // Bail on non-finite initial residuals.
    // Without this check, NaN propagates through the iteration loop,
    // `trialError < NaN` is always false so no step is ever accepted,
    // and we silently run to maxIterations reporting `converged=false`
    // with garbage coefficients.
    for (float r : residuals)
    {
        if (!std::isfinite(r))
        {
            result.statusMessage =
                "Failed: non-finite residual on initial evaluation "
                "(check input domain — inputs may cross a safe-math guard "
                "or the formula may produce NaN/Inf for the given data)";
            result.iterations = 0;
            result.finalError = std::numeric_limits<float>::infinity();
            for (size_t j = 0; j < N; ++j)
                result.coefficients[coeffNames[j]] = coeffValues[j];
            return result;
        }
    }

    // Accumulate error in double precision — matches workbench v1.3.0 fix.
    // Single-precision sums over thousands of squared residuals lose bits
    // in the low end. In weighted mode the sum of squares
    // is weighted: sum_i (w_i · r_i²).
    double currentError = 0.0;
    double sumSqObserved = 0.0;  // weighted too: the size every stop test below compares with
    for (size_t i = 0; i < residuals.size(); ++i)
    {
        const double r = static_cast<double>(residuals[i]);
        const double observed = static_cast<double>(data[i].observed);
        const double w = weighted ? static_cast<double>(std::max(0.0f, weights[i]))
                                  : 1.0;
        currentError += w * r * r;
        sumSqObserved += w * observed * observed;
    }

    float lambda = config.initialLambda;

    // LM iteration loop
    int iter = 0;
    for (; iter < config.maxIterations; ++iter)
    {
        if (currentError <= roundingError(sumSqObserved))
        {
            result.converged = true;
            result.statusMessage = "Converged (error within float rounding)";
            break;
        }

        // Compute Jacobian (M × N)
        std::vector<float> J;
        computeJacobian(*expr, data, coeffNames, coeffValues,
                        config.finiteDiffStep, J);

        // Compute J^T W J (N × N) and J^T W r (N × 1).
        // Weighted normal equations: scaling row i of [J | r] by
        // sqrt(w_i) is algebraically identical to multiplying J^T*J
        // and J^T*r by diag(w). We fold the weight directly into the
        // accumulation so we don't materialise the scaled Jacobian.
        std::vector<float> JtJ(N * N, 0.0f);
        std::vector<float> JtR(N, 0.0f);

        for (size_t i = 0; i < M; ++i)
        {
            const float w = weighted ? std::max(0.0f, weights[i]) : 1.0f;
            if (w == 0.0f) continue;
            for (size_t j = 0; j < N; ++j)
            {
                float Jij = J[i * N + j];
                JtR[j] += w * Jij * residuals[i];
                for (size_t k = j; k < N; ++k)
                {
                    float val = w * Jij * J[i * N + k];
                    JtJ[j * N + k] += val;
                    if (k != j)
                        JtJ[k * N + j] += val;
                }
            }
        }

        // The length of each Jacobian column: how strongly that coefficient
        // moves the prediction. 1 for a coefficient that does not move it.
        std::vector<float> columnLength(N, 1.0f);
        for (size_t j = 0; j < N; ++j)
        {
            if (JtJ[j * N + j] > 0.0f)
                columnLength[j] = std::sqrt(JtJ[j * N + j]);
        }

        // Check gradient convergence. The gradient carries the units of the
        // data, so it is compared with the size of the data and the column.
        const double dataLength = std::sqrt(sumSqObserved);
        bool isFlat = true;
        for (size_t j = 0; j < N && isFlat; ++j)
        {
            isFlat = std::fabs(static_cast<double>(JtR[j]))
                <= static_cast<double>(config.gradientThreshold)
                   * static_cast<double>(columnLength[j]) * dataLength;
        }
        if (isFlat)
        {
            result.converged = true;
            result.statusMessage = "Converged (gradient below threshold)";
            break;
        }

        // Divide by the column lengths, so the solver's limits do not depend on
        // the units of the data, and add lambda * diagonal (Marquardt damping).
        std::vector<float> A = JtJ;
        std::vector<float> scaledJtR = JtR;
        for (size_t j = 0; j < N; ++j)
        {
            for (size_t k = 0; k < N; ++k)
                A[j * N + k] = A[j * N + k] / columnLength[j] / columnLength[k];
            scaledJtR[j] /= columnLength[j];
            const float diagVal = std::max(A[j * N + j], 1e-10f);  // Prevent zero diagonal
            A[j * N + j] += lambda * diagVal;
        }

        // Solve (J^T*J + lambda*D) * delta = J^T * r
        std::vector<float> delta;
        if (!solveLinearSystem(A, scaledJtR, static_cast<int>(N), delta))
        {
            // System singular — increase lambda and retry
            lambda *= config.lambdaUpFactor;
            if (lambda > 1e15f)
            {
                result.statusMessage = "Failed: singular normal equations";
                break;
            }
            continue;
        }

        // Trial step: new coefficients
        std::vector<float> trialCoeffs(N);
        for (size_t j = 0; j < N; ++j)
            trialCoeffs[j] = coeffValues[j] - delta[j] / columnLength[j];

        // Evaluate trial error
        std::vector<float> trialResiduals;
        computeResiduals(*expr, data, coeffNames, trialCoeffs, trialResiduals);

        // Reject trial steps that produce non-finite
        // residuals rather than letting NaN pollute the accumulator.
        bool trialFinite = true;
        for (float r : trialResiduals)
        {
            if (!std::isfinite(r)) { trialFinite = false; break; }
        }
        if (!trialFinite)
        {
            lambda *= config.lambdaUpFactor;
            if (lambda > 1e15f)
            {
                result.statusMessage =
                    "Failed: trial step produced non-finite residuals";
                break;
            }
            continue;
        }

        double trialError = 0.0;
        for (size_t i = 0; i < trialResiduals.size(); ++i)
        {
            const double r = static_cast<double>(trialResiduals[i]);
            const double w = weighted ? static_cast<double>(std::max(0.0f, weights[i]))
                                      : 1.0;
            trialError += w * r * r;
        }

        if (trialError < currentError)
        {
            // Accept step
            coeffValues = trialCoeffs;
            residuals = trialResiduals;

            double relChange = (currentError - trialError) / currentError;
            currentError = trialError;
            lambda /= config.lambdaDownFactor;

            if (relChange < static_cast<double>(config.convergenceThreshold))
            {
                result.converged = true;
                result.statusMessage = "Converged (error change below threshold)";
                break;
            }
        }
        else if (trialError - currentError
                 <= static_cast<double>(config.convergenceThreshold) * currentError)
        {
            // A step that neither helps nor harms: the bottom of the curve.
            result.converged = true;
            result.statusMessage = "Converged (error change below threshold)";
            break;
        }
        else
        {
            // Reject step — increase damping
            lambda *= config.lambdaUpFactor;
            if (lambda > 1e15f)
            {
                result.statusMessage = "Failed: lambda exceeded maximum";
                break;
            }
        }
    }

    if (iter >= config.maxIterations && !result.converged)
        result.statusMessage = "Reached maximum iterations";

    // Store final coefficients
    result.iterations = iter;
    result.finalError = static_cast<float>(currentError);
    for (size_t j = 0; j < N; ++j)
        result.coefficients[coeffNames[j]] = coeffValues[j];

    computeStatistics(*expr, data, coeffNames, coeffValues, result);

    return result;
}

} // namespace Vestige
