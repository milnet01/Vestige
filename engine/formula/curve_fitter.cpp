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

/// The cube root of the float rounding error: the step, as a share of the
/// coefficient, at which a central difference loses about as much to rounding
/// as to the formula's curvature.
constexpr float WIDE_RELATIVE_STEP = 5e-3f;

/// The equations of one Gauss-Newton step, J^T W J * step = J^T W r. Each
/// coefficient is measured in units of its own column length, so no limit on
/// these numbers depends on the units of the data.
struct NormalEquations
{
    std::vector<double> matrix;        ///< N x N; 1 on the diagonal, 0 for a column of zeros
    std::vector<double> gradient;      ///< N
    std::vector<double> columnLength;  ///< How strongly each coefficient moves the prediction; 1 if not at all
    bool isFinite = true;
};

/// @param weights Empty for equal weights.
NormalEquations buildNormalEquations(const std::vector<float>& jacobian,
                                     const std::vector<float>& residuals,
                                     const std::vector<float>& weights, size_t N)
{
    // In double: the square of a float can be too large or too small for one.
    NormalEquations eq;
    eq.matrix.assign(N * N, 0.0);
    eq.gradient.assign(N, 0.0);
    eq.columnLength.assign(N, 1.0);

    // Weighting folds into the sums: scaling row i of [J | r] by sqrt(w_i) is
    // the same as multiplying J^T J and J^T r by diag(w).
    for (size_t i = 0; i < residuals.size(); ++i)
    {
        const double w = weights.empty() ? 1.0 : static_cast<double>(std::max(0.0f, weights[i]));
        if (w == 0.0) continue;
        for (size_t j = 0; j < N; ++j)
        {
            const double Jij = static_cast<double>(jacobian[i * N + j]);
            eq.gradient[j] += w * Jij * static_cast<double>(residuals[i]);
            for (size_t k = 0; k < N; ++k)
                eq.matrix[j * N + k] += w * Jij * static_cast<double>(jacobian[i * N + k]);
        }
    }

    const auto isFinite = [](double v) { return std::isfinite(v); };
    eq.isFinite = std::all_of(eq.matrix.begin(), eq.matrix.end(), isFinite)
               && std::all_of(eq.gradient.begin(), eq.gradient.end(), isFinite);

    for (size_t j = 0; j < N; ++j)
    {
        if (eq.matrix[j * N + j] > 0.0)
            eq.columnLength[j] = std::sqrt(eq.matrix[j * N + j]);
    }
    for (size_t j = 0; j < N; ++j)
    {
        eq.gradient[j] /= eq.columnLength[j];
        for (size_t k = 0; k < N; ++k)
            eq.matrix[j * N + k] = eq.matrix[j * N + k] / eq.columnLength[j] / eq.columnLength[k];
    }
    return eq;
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

float CurveFitter::finiteDifferenceStep(float value, float step, float relativeStep)
{
    // An absolute step is below the ULP of any float above ~330,
    // so `value + step == value` exactly: both evaluations return the
    // same number, the Jacobian column is all zeros, the gradient is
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
    if (value + h == value || value - h == value)
        h = std::fmax(std::fabs(value) * step, step);
    return std::fmax(h, std::fabs(value) * relativeStep);
}

void CurveFitter::computeJacobian(const ExprNode& expr,
                                  const std::vector<DataPoint>& data,
                                  const std::vector<std::string>& coeffNames,
                                  const std::vector<float>& coeffValues,
                                  float step,
                                  std::vector<float>& jacobian,
                                  float relativeStep)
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
                const float h = finiteDifferenceStep(val, step, relativeStep);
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

bool CurveFitter::solveLinearSystem(std::vector<double> A, std::vector<double> b,
                                    int n, std::vector<double>& x)
{
    // Gaussian elimination with partial pivoting
    x.resize(static_cast<size_t>(n));

    for (int col = 0; col < n; ++col)
    {
        // Find pivot
        int pivotRow = col;
        double pivotVal = std::abs(A[static_cast<size_t>(col) * static_cast<size_t>(n)
                                    + static_cast<size_t>(col)]);
        for (int row = col + 1; row < n; ++row)
        {
            double val = std::abs(A[static_cast<size_t>(row) * static_cast<size_t>(n)
                                   + static_cast<size_t>(col)]);
            if (val > pivotVal)
            {
                pivotRow = row;
                pivotVal = val;
            }
        }

        if (pivotVal < 1e-15)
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
        double diag = A[static_cast<size_t>(col) * static_cast<size_t>(n)
                       + static_cast<size_t>(col)];
        for (int row = col + 1; row < n; ++row)
        {
            double factor = A[static_cast<size_t>(row) * static_cast<size_t>(n)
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
        double sum = b[static_cast<size_t>(row)];
        for (int k = row + 1; k < n; ++k)
        {
            sum -= A[static_cast<size_t>(row) * static_cast<size_t>(n)
                     + static_cast<size_t>(k)] * x[static_cast<size_t>(k)];
        }
        double diag = A[static_cast<size_t>(row) * static_cast<size_t>(n)
                       + static_cast<size_t>(row)];
        if (std::abs(diag) < 1e-15)
            return false;
        x[static_cast<size_t>(row)] = sum / diag;
    }

    return true;
}

bool CurveFitter::isAtBottom(const ExprNode& expr,
                             const std::vector<DataPoint>& data,
                             const std::vector<float>& weights,
                             const std::vector<std::string>& coeffNames,
                             const std::vector<float>& coeffValues,
                             const std::vector<float>& residuals,
                             const FitConfig& config,
                             double currentError, double smallestGain)
{
    std::vector<float> J;
    computeJacobian(expr, data, coeffNames, coeffValues, config.finiteDiffStep, J, WIDE_RELATIVE_STEP);
    const size_t N = coeffNames.size();
    NormalEquations eq = buildNormalEquations(J, residuals, weights, N);
    if (!eq.isFinite)
        return false;

    // The rounding of the predictions hides a coefficient that moves them
    // hardly more than that. Nothing can be said about such a one.
    double sumSqPredicted = 0.0;
    for (size_t i = 0; i < data.size(); ++i)
    {
        const double w = weights.empty() ? 1.0 : static_cast<double>(std::max(0.0f, weights[i]));
        const double predicted = static_cast<double>(residuals[i])
                               + static_cast<double>(data[i].observed);
        sumSqPredicted += w * predicted * predicted;
    }
    const double predictionRounding = std::sqrt(sumSqPredicted)
        * static_cast<double>(std::numeric_limits<float>::epsilon());
    for (size_t j = 0; j < N; ++j)
    {
        const double h = static_cast<double>(
            finiteDifferenceStep(coeffValues[j], config.finiteDiffStep, WIDE_RELATIVE_STEP));
        constexpr double CLEARLY_VISIBLE = 10.0;
        if (eq.matrix[j * N + j] == 0.0
            || eq.columnLength[j] * h < CLEARLY_VISIBLE * predictionRounding)
            return false;
    }

    // Coefficients that only act together, as a in a * b, have many equal best
    // values. A trace of damping picks one; the gain is the same for all.
    for (size_t j = 0; j < N; ++j)
        eq.matrix[j * N + j] += 1e-6;
    std::vector<double> step;
    if (!solveLinearSystem(eq.matrix, eq.gradient, static_cast<int>(N), step))
        return false;
    double expectedGain = 0.0;
    for (size_t j = 0; j < N; ++j)
        expectedGain += step[j] * eq.gradient[j];

    // The steps themselves use coarser derivatives than these, so the fit comes
    // to rest a little off the best values: within this share of the error.
    constexpr double SHARE_LEFT = 1e-4;
    return expectedGain <= std::max(SHARE_LEFT * currentError, smallestGain);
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
    const std::vector<float> usedWeights = weighted ? weights : std::vector<float>{};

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
    float relativeStep = 0.0f;
    bool stepWasRejected = false;
    // A step can also change next to nothing because the damping made it tiny,
    // so an unchanged error alone does not mean the best values are found.
    const auto atBottom = [&]
    {
        return isAtBottom(*expr, data, usedWeights, coeffNames, coeffValues, residuals,
                          config, currentError, roundingError(sumSqObserved));
    };

    // LM iteration loop
    int iter = 0;
    for (; iter < config.maxIterations; ++iter)
    {
        // Compute Jacobian (M × N)
        std::vector<float> J;
        computeJacobian(*expr, data, coeffNames, coeffValues,
                        config.finiteDiffStep, J, relativeStep);

        const NormalEquations eq = buildNormalEquations(J, residuals, usedWeights, N);
        if (!eq.isFinite)
        {
            result.statusMessage = "Failed: the formula's derivative is not finite";
            break;
        }

        // Check gradient convergence. The gradient carries the units of the
        // data, so it is compared with the size of the data.
        const double dataLength = std::sqrt(sumSqObserved);
        bool isFlat = true;
        for (size_t j = 0; j < N && isFlat; ++j)
        {
            isFlat = std::fabs(eq.gradient[j])
                <= static_cast<double>(config.gradientThreshold) * dataLength;
        }
        // A coefficient that moves no prediction also has no gradient, wherever
        // its best value is. Unless the fit is exact, that is not convergence.
        std::string unseen;
        if (isFlat && currentError > roundingError(sumSqObserved))
        {
            for (size_t j = 0; j < N; ++j)
            {
                if (eq.matrix[j * N + j] == 0.0)
                    unseen += (unseen.empty() ? "'" : ", '") + coeffNames[j] + "'";
            }
        }
        if (!unseen.empty())
        {
            if (relativeStep == 0.0f)
            {
                relativeStep = WIDE_RELATIVE_STEP;  // a larger change may show
                continue;
            }
            result.statusMessage = "Failed: a small change of " + unseen
                + " does not show in the predictions; try another starting value";
            break;
        }
        if (isFlat)
        {
            result.converged = true;
            result.statusMessage = "Converged (gradient below threshold)";
            break;
        }

        // Add lambda * diagonal (Marquardt damping)
        std::vector<double> A = eq.matrix;
        for (size_t j = 0; j < N; ++j)
        {
            const double diagVal = std::max(A[j * N + j], 1e-10);  // Prevent zero diagonal
            A[j * N + j] += static_cast<double>(lambda) * diagVal;
        }

        // Solve (J^T*J + lambda*D) * delta = J^T * r
        std::vector<double> delta;
        if (!solveLinearSystem(A, eq.gradient, static_cast<int>(N), delta))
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
            trialCoeffs[j] = static_cast<float>(static_cast<double>(coeffValues[j])
                                                - delta[j] / eq.columnLength[j]);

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

        stepWasRejected = trialError >= currentError;
        if (!stepWasRejected)
        {
            // Accept step
            coeffValues = trialCoeffs;
            residuals = trialResiduals;

            double relChange = (currentError - trialError) / currentError;
            currentError = trialError;
            lambda /= config.lambdaDownFactor;

            if (relChange < static_cast<double>(config.convergenceThreshold) && atBottom())
            {
                result.converged = true;
                result.statusMessage = "Converged (error change below threshold)";
                break;
            }
        }
        else if (trialError - currentError
                     <= static_cast<double>(config.convergenceThreshold) * currentError
                 && atBottom())
        {
            // A step that neither helps nor harms, with no better one in sight.
            result.converged = true;
            result.statusMessage = "Converged (error change below threshold)";
            break;
        }
        else
        {
            // Reject step — increase damping
            lambda *= config.lambdaUpFactor;
            if (lambda > 1e15f && relativeStep == 0.0f)
            {
                // Stuck short of the best values. The narrow step gives
                // derivatives that are mostly rounding once the coefficients
                // are large, so go on from here with the wide one.
                relativeStep = WIDE_RELATIVE_STEP;
                lambda = config.initialLambda;
            }
            else if (lambda > 1e15f)
            {
                result.statusMessage = "Failed: lambda exceeded maximum";
                break;
            }
        }
    }

    if (iter >= config.maxIterations && !result.converged)
        result.statusMessage = "Reached maximum iterations";

    // Rounding is judged only once no step helps: the total error can be small
    // beside the largest values while a small coefficient is still far off.
    if (!result.converged && stepWasRejected && currentError <= roundingError(sumSqObserved))
    {
        result.converged = true;
        result.statusMessage = "Converged (error within float rounding)";
    }

    // Store final coefficients
    result.iterations = iter;
    result.finalError = static_cast<float>(currentError);
    for (size_t j = 0; j < N; ++j)
        result.coefficients[coeffNames[j]] = coeffValues[j];

    computeStatistics(*expr, data, coeffNames, coeffValues, result);

    return result;
}

} // namespace Vestige
