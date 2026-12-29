// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "reference_harness.h"

#include "fit_diagnostics.h"
#include "formula/expression_eval.h"
#include "formula/formula.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <stdexcept>

namespace Vestige
{

namespace
{

/// Throws unless @a j is an object whose keys are all in @a known or start with
/// '$', as "$comment" does. An ignored key would leave a case checking less
/// than its author thinks.
void requireKnownKeys(const nlohmann::json& j, const std::string& where,
                      std::initializer_list<const char*> known)
{
    if (!j.is_object())
        throw std::runtime_error(where + " is not an object");
    for (const auto& entry : j.items())
    {
        const std::string& key = entry.key();
        const bool isKnown = key.rfind('$', 0) == 0
            || std::find(known.begin(), known.end(), key) != known.end();
        if (!isKnown)
            throw std::runtime_error("unknown key '" + key + "' in " + where);
    }
}

/// The member @a key, or an empty object without one. Throws unless it is an object.
nlohmann::json objectMember(const nlohmann::json& j, const char* key)
{
    const nlohmann::json member = j.value(key, nlohmann::json::object());
    if (!member.is_object())
        throw std::runtime_error(std::string("'") + key + "' is not an object");
    return member;
}

InputSweep parseInputSweep(const nlohmann::json& j, const std::string& input)
{
    requireKnownKeys(j, "the sweep of '" + input + "'", {"values", "min", "max", "step", "count"});
    InputSweep s;
    if (j.contains("values")) s.values = j["values"].get<std::vector<float>>();
    if (j.contains("min"))   s.min   = j["min"].get<float>();
    if (j.contains("max"))   s.max   = j["max"].get<float>();
    if (j.contains("step"))  s.step  = j["step"].get<float>();
    if (j.contains("count")) s.count = j["count"].get<int>();
    return s;
}

CoefficientBound parseCoefficientBound(const nlohmann::json& j, const std::string& coefficient)
{
    requireKnownKeys(j, "the bound of '" + coefficient + "'",
                     {"expected", "tolerance", "relative_tolerance"});
    CoefficientBound b;
    b.expected = j.at("expected").get<float>();
    if (j.contains("tolerance"))
        b.absolute_tolerance = j["tolerance"].get<float>();
    if (j.contains("relative_tolerance"))
        b.relative_tolerance = j["relative_tolerance"].get<float>();
    return b;
}

EvaluationPoint parseEvaluationPoint(const nlohmann::json& j)
{
    requireKnownKeys(j, "an evaluation point", {"inputs", "expected_output", "tolerance"});
    EvaluationPoint p;
    const nlohmann::json inputs = objectMember(j, "inputs");
    for (const auto& it : inputs.items())
        p.inputs[it.key()] = it.value().get<float>();
    p.expected_output = j.at("expected_output").get<float>();
    if (j.contains("tolerance"))
        p.tolerance = j["tolerance"].get<float>();
    return p;
}

/// Throws on a field of the wrong type and on a key it does not know.
ReferenceCase parseReferenceCase(const nlohmann::json& j)
{
    requireKnownKeys(j, "the case",
                     {"formula_name", "notes", "reference_formula", "canonical_coefficients",
                      "input_sweep", "expected", "weights", "evaluation_points"});
    ReferenceCase c;
    c.formula_name = j.value("formula_name", "");
    c.notes = j.value("notes", "");
    c.reference_formula = j.value("reference_formula", "");

    const nlohmann::json coefficients = objectMember(j, "canonical_coefficients");
    for (const auto& it : coefficients.items())
        c.canonical_coefficients[it.key()] = it.value().get<float>();

    const nlohmann::json sweeps = objectMember(j, "input_sweep");
    for (const auto& it : sweeps.items())
        c.input_sweep[it.key()] = parseInputSweep(it.value(), it.key());

    const nlohmann::json e = objectMember(j, "expected");
    requireKnownKeys(e, "'expected'", {"r_squared_min", "rmse_max", "max_abs_error_max",
                                       "must_converge", "coefficients"});
    c.r_squared_min     = e.value("r_squared_min",     c.r_squared_min);
    c.rmse_max          = e.value("rmse_max",          c.rmse_max);
    c.max_abs_error_max = e.value("max_abs_error_max", c.max_abs_error_max);
    c.must_converge     = e.value("must_converge",     c.must_converge);
    const nlohmann::json bounds = objectMember(e, "coefficients");
    for (const auto& it : bounds.items())
        c.coefficient_bounds[it.key()] = parseCoefficientBound(it.value(), it.key());

    if (j.contains("weights"))
        c.weights = j["weights"].get<std::vector<float>>();

    if (j.contains("evaluation_points"))
    {
        if (!j["evaluation_points"].is_array())
            throw std::runtime_error("'evaluation_points' is not a list");
        for (const auto& ep : j["evaluation_points"])
            c.evaluation_points.push_back(parseEvaluationPoint(ep));
    }
    return c;
}

} // namespace

// ---------------------------------------------------------------------------
// loadReferenceCase
// ---------------------------------------------------------------------------

std::optional<ReferenceCase>
loadReferenceCase(const std::string& path, std::string& errorOut)
{
    std::ifstream in(path);
    if (!in)
    {
        errorOut = "cannot open: " + path;
        return std::nullopt;
    }

    // A field of the wrong type throws as well as text that is not JSON.
    try
    {
        nlohmann::json j;
        in >> j;
        ReferenceCase c = parseReferenceCase(j);
        if (c.formula_name.empty())
        {
            errorOut = "missing formula_name";
            return std::nullopt;
        }
        return c;
    }
    catch (const std::exception& e)
    {
        errorOut = std::string("parse error: ") + e.what();
        return std::nullopt;
    }
}

// ---------------------------------------------------------------------------
// synthesizeDataset
// ---------------------------------------------------------------------------

namespace
{

// A reference-case file is repo-authored, but a typo (a tiny step, a huge
// count) must not run away: samples per input and total combinations are
// bounded, and an input over the limit is swept as its first value only. The
// first bound met is written to cutShort, since the samples then cover only
// part of what was asked for.
constexpr double kMaxSweepSamplesPerInput = 10000.0;
constexpr size_t kMaxSweepCombinations = 100000;

// Recursively walk the sweep maps to generate a cartesian product of
// input points. Each full combination becomes one DataPoint after
// evaluating the formula at the canonical coefficients.
void sweepRecurse(
    const std::vector<std::pair<std::string, InputSweep>>& sweeps,
    size_t idx,
    std::map<std::string, float>& current,
    std::vector<std::map<std::string, float>>& out,
    std::string& cutShort)
{
    if (out.size() >= kMaxSweepCombinations)
    {
        if (cutShort.empty())
        {
            cutShort = "the inputs together ask for more than "
                     + std::to_string(kMaxSweepCombinations) + " samples";
        }
        return;
    }
    if (idx >= sweeps.size())
    {
        out.push_back(current);
        return;
    }
    const auto& [name, sweep] = sweeps[idx];
    const auto tooManySamples = [&](double samples)
    {
        if (samples <= kMaxSweepSamplesPerInput)
        {
            return false;
        }
        if (cutShort.empty())
        {
            cutShort = "input '" + name + "' asks for more than "
                     + std::to_string(static_cast<int>(kMaxSweepSamplesPerInput)) + " samples";
        }
        return true;
    };
    if (!sweep.values.empty())
    {
        // Form 1: explicit value list.
        for (float v : sweep.values)
        {
            current[name] = v;
            sweepRecurse(sweeps, idx + 1, current, out, cutShort);
        }
    }
    else if (sweep.step > 0.0f && sweep.max > sweep.min
             && tooManySamples(
                    (static_cast<double>(sweep.max) - static_cast<double>(sweep.min))
                    / static_cast<double>(sweep.step) + 1.0))
    {
        current[name] = sweep.min;
        sweepRecurse(sweeps, idx + 1, current, out, cutShort);
    }
    else if (sweep.step > 0.0f && sweep.max > sweep.min)
    {
        // Form 2: step-based sweep across [min, max]. Both endpoints
        // included; uses integer step count to avoid float drift so
        // the final sample lands exactly on `max` when the range is
        // an integer multiple of `step`.
        const double span = static_cast<double>(sweep.max)
                          - static_cast<double>(sweep.min);
        const int n = static_cast<int>(std::floor(span
                       / static_cast<double>(sweep.step))) + 1;
        for (int i = 0; i < n; ++i)
        {
            current[name] = static_cast<float>(
                static_cast<double>(sweep.min) + static_cast<double>(sweep.step) * i);
            sweepRecurse(sweeps, idx + 1, current, out, cutShort);
        }
        // Include max explicitly if the last generated point fell
        // short (e.g. range 0.1 step 0.03 → samples at 0.0, 0.03, 0.06, 0.09
        // and we want to also hit 0.1 as the tail sample).
        const float lastSampled = static_cast<float>(
            static_cast<double>(sweep.min) + static_cast<double>(sweep.step) * (n - 1));
        if (lastSampled < sweep.max - 1e-6f * std::max(1.0f, std::fabs(sweep.max)))
        {
            current[name] = sweep.max;
            sweepRecurse(sweeps, idx + 1, current, out, cutShort);
        }
    }
    else if (sweep.count >= 2 && sweep.max > sweep.min
             && tooManySamples(static_cast<double>(sweep.count)))
    {
        current[name] = sweep.min;
        sweepRecurse(sweeps, idx + 1, current, out, cutShort);
    }
    else if (sweep.count >= 2 && sweep.max > sweep.min)
    {
        // Form 3: count-based equally-spaced sweep across [min, max].
        const float step = (sweep.max - sweep.min)
                           / static_cast<float>(sweep.count - 1);
        for (int i = 0; i < sweep.count; ++i)
        {
            current[name] = sweep.min + step * static_cast<float>(i);
            sweepRecurse(sweeps, idx + 1, current, out, cutShort);
        }
    }
    else
    {
        // Malformed sweep — produce the default value so the case
        // still runs (and fails loudly via RMSE/R²).
        current[name] = sweep.min;
        sweepRecurse(sweeps, idx + 1, current, out, cutShort);
    }
}

} // namespace

std::vector<DataPoint>
synthesizeDataset(const ReferenceCase& c, const FormulaLibrary& library, std::string* cutShort)
{
    if (cutShort)
        cutShort->clear();
    std::vector<DataPoint> out;
    // FW W9: a cross-formula case sources its targets from the
    // reference formula, seeded with that formula's own defaults so a
    // case need only name the coefficients it changes.
    const bool cross = !c.reference_formula.empty();
    const FormulaDefinition* source =
        library.findByName(cross ? c.reference_formula : c.formula_name);
    if (!source) return out;

    const ExprNode* expr = source->getExpression(QualityTier::FULL);
    if (!expr) return out;

    // Stable iteration order for sweep unrolling.
    std::vector<std::pair<std::string, InputSweep>> sweeps(
        c.input_sweep.begin(), c.input_sweep.end());

    std::vector<std::map<std::string, float>> combos;
    std::map<std::string, float> current;
    std::string sweepCutShort;
    sweepRecurse(sweeps, 0, current, combos, sweepCutShort);
    if (cutShort)
        *cutShort = sweepCutShort;

    ExpressionEvaluator eval;
    for (const auto& combo : combos)
    {
        // Inputs + canonical coefficients in the same map — the
        // evaluator treats variables and coefficients identically.
        ExpressionEvaluator::VariableMap vars;
        for (const auto& [k, v] : combo) vars[k] = v;
        if (cross)
        {
            for (const auto& [k, v] : source->coefficients) vars[k] = v;
        }
        for (const auto& [k, v] : c.canonical_coefficients) vars[k] = v;

        DataPoint dp;
        // DataPoint::variables is std::unordered_map; `combo` is
        // std::map. Copy key-by-key rather than relying on an
        // implicit conversion.
        for (const auto& [k, v] : combo) dp.variables[k] = v;
        dp.observed = eval.evaluate(*expr, vars);
        out.push_back(std::move(dp));
    }
    return out;
}

// ---------------------------------------------------------------------------
// executeReferenceCase
// ---------------------------------------------------------------------------

namespace
{

/// True when a bad fit could fail the case. must_converge alone is no such
/// limit: a fit can settle far from the data.
bool limitsTheFit(const ReferenceCase& c)
{
    return c.r_squared_min > 0.0f || std::isfinite(c.rmse_max) || std::isfinite(c.max_abs_error_max)
        || std::any_of(c.coefficient_bounds.begin(), c.coefficient_bounds.end(),
                       [](const auto& entry)
                       {
                           return entry.second.absolute_tolerance.has_value()
                               || entry.second.relative_tolerance.has_value();
                       });
}

} // namespace

ReferenceResult
executeReferenceCase(const ReferenceCase& c, const FormulaLibrary& library)
{
    ReferenceResult r;
    r.formula_name = c.formula_name;

    const FormulaDefinition* formula = library.findByName(c.formula_name);
    if (!formula)
    {
        r.failures.push_back("formula not found in library: " + c.formula_name);
        return r;
    }

    // Mode 2: evaluation-regression. The spec commits golden
    // input → expected output points and we assert the FULL-tier
    // expression still reproduces them. When evaluation_points is
    // present it wins; the fit path below is skipped.
    //
    // Coefficient-bearing formulas are supported here: the var map is
    // seeded with the formula's library-default coefficients first, then
    // the golden point's `inputs` are applied on top (inputs win on a
    // key collision). This locks each formula at its shipped default
    // coefficients — changing a default makes a golden test fail — while
    // a golden point may still probe a non-default coefficient by naming
    // it under `inputs`. This is the same coefficients-as-variables
    // mechanism synthesizeDataset uses, in the reverse order (mode 1
    // applies inputs then coefficients so coefficients win; mode 2
    // applies coefficients then inputs so inputs win).
    if (!c.evaluation_points.empty())
    {
        const ExprNode* expr = formula->getExpression(QualityTier::FULL);
        if (!expr)
        {
            r.failures.push_back("formula has no FULL-tier expression: "
                                 + c.formula_name);
            return r;
        }
        r.n_points = static_cast<int>(c.evaluation_points.size());
        ExpressionEvaluator eval;
        for (size_t i = 0; i < c.evaluation_points.size(); ++i)
        {
            const auto& pt = c.evaluation_points[i];
            ExpressionEvaluator::VariableMap vars;
            for (const auto& [k, v] : formula->coefficients) vars[k] = v;
            for (const auto& [k, v] : pt.inputs) vars[k] = v;
            float actual = 0.0f;
            try
            {
                actual = eval.evaluate(*expr, vars);
            }
            catch (const std::exception& e)
            {
                r.failures.push_back("evaluation point " + std::to_string(i)
                                     + " cannot be evaluated: " + e.what());
                continue;
            }
            // Written as `!(diff <= tol)` so a NaN result fails rather
            // than silently passing (NaN compares false to everything).
            const float diff = std::abs(actual - pt.expected_output);
            if (!(diff <= pt.tolerance))
            {
                std::ostringstream oss;
                oss << "evaluation point " << i << " {";
                bool first = true;
                for (const auto& [k, v] : pt.inputs)
                {
                    oss << (first ? "" : ", ") << k << "=" << v;
                    first = false;
                }
                oss << "} evaluated to " << actual << " (expected "
                    << pt.expected_output << " ± " << pt.tolerance << ")";
                r.failures.push_back(oss.str());
            }
        }
        r.passed = r.failures.empty();
        return r;
    }

    if (!c.reference_formula.empty() && !library.findByName(c.reference_formula))
    {
        r.failures.push_back("reference formula not found in library: "
                             + c.reference_formula);
        return r;
    }

    // The evaluator throws on a variable neither the sweep nor the
    // coefficients define — a spec bug, reported like any other.
    std::vector<DataPoint> data;
    std::string cutShort;
    try
    {
        data = synthesizeDataset(c, library, &cutShort);
    }
    catch (const std::exception& e)
    {
        r.failures.push_back(std::string("cannot synthesize dataset: ") + e.what());
        return r;
    }
    r.n_points = static_cast<int>(data.size());
    if (!cutShort.empty())
    {
        r.failures.push_back("the sweep was cut short, so the case would check only part of it: "
                             + cutShort);
        return r;
    }
    if (data.empty())
    {
        r.failures.push_back("synthesized dataset is empty — "
                             "check input_sweep spec");
        return r;
    }

    // If explicit weights were declared but don't line up with the
    // synthesized dataset, it's a spec bug — surface the mismatch as
    // a failure rather than silently dropping the weights.
    std::vector<float> weights;
    if (!c.weights.empty())
    {
        if (c.weights.size() != data.size())
        {
            std::ostringstream oss;
            oss << "weights vector length " << c.weights.size()
                << " does not match synthesized dataset length "
                << data.size();
            r.failures.push_back(oss.str());
            return r;
        }
        weights = c.weights;
    }

    if (!limitsTheFit(c))
    {
        r.failures.push_back("the case sets no limit on the fit, so it checks nothing: 'expected' "
                             "needs r_squared_min, rmse_max, max_abs_error_max or a coefficient "
                             "with a tolerance");
        return r;
    }

    // Start the fit from the formula library's default coefficients
    // (NOT from the canonical ones — that would be tautological).
    // The fitter's job is to recover the canonical values from
    // cold initial guesses; starting from the answer would pass
    // even if LM were completely broken.
    const auto fit = weights.empty()
        ? CurveFitter::fit(*formula, data, formula->coefficients,
                           QualityTier::FULL, {})
        : CurveFitter::fitWeighted(*formula, data, weights,
                                   formula->coefficients,
                                   QualityTier::FULL, {});
    r.fit = fit;
    if (!hasFitNumbers(fit))
    {
        r.failures.push_back("the fit did not run: " + fit.statusMessage);
        return r;
    }

    if (c.must_converge && !fit.converged)
    {
        r.failures.push_back("did not converge: " + fit.statusMessage);
    }

    // Each limit is written as !(within it), so a NaN fails.
    if (!(fit.rSquared >= c.r_squared_min))
    {
        std::ostringstream oss;
        oss << "r_squared " << fit.rSquared << " < "
            << c.r_squared_min << " (minimum)";
        r.failures.push_back(oss.str());
    }

    if (!(fit.rmse <= c.rmse_max))
    {
        std::ostringstream oss;
        oss << "rmse " << fit.rmse << " > " << c.rmse_max << " (maximum)";
        r.failures.push_back(oss.str());
    }

    if (!(fit.maxError <= c.max_abs_error_max))
    {
        std::ostringstream oss;
        oss << "max_abs_error " << fit.maxError << " > "
            << c.max_abs_error_max << " (maximum)";
        r.failures.push_back(oss.str());
    }

    for (const auto& [name, bound] : c.coefficient_bounds)
    {
        auto it = fit.coefficients.find(name);
        if (it == fit.coefficients.end())
        {
            r.failures.push_back("fit missing coefficient: " + name);
            continue;
        }
        const float actual = it->second;
        const float diff = std::abs(actual - bound.expected);
        bool ok = true;
        if (bound.absolute_tolerance.has_value())
            ok = ok && diff <= *bound.absolute_tolerance;
        if (bound.relative_tolerance.has_value())
        {
            const float rel = bound.expected != 0.0f
                ? diff / std::abs(bound.expected)
                : diff;
            ok = ok && rel <= *bound.relative_tolerance;
        }
        if (!ok)
        {
            std::ostringstream oss;
            oss << "coefficient " << name
                << " recovered as " << actual
                << " (expected " << bound.expected;
            if (bound.absolute_tolerance.has_value())
                oss << ", abs_tol " << *bound.absolute_tolerance;
            if (bound.relative_tolerance.has_value())
                oss << ", rel_tol " << *bound.relative_tolerance;
            oss << ")";
            r.failures.push_back(oss.str());
        }
    }

    r.passed = r.failures.empty();
    return r;
}

} // namespace Vestige
