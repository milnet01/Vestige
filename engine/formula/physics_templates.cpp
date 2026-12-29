// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_templates.cpp
/// @brief Built-in physics and rendering formula template implementations.
#include "formula/physics_templates.h"

namespace Vestige
{

// Convenience aliases
using E = ExprNode;
using QT = QualityTier;
using VT = FormulaValueType;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// @brief Shorthand: literal node
static std::unique_ptr<ExprNode> lit(float v) { return E::literal(v); }

/// @brief Shorthand: variable node
static std::unique_ptr<ExprNode> var(const std::string& n) { return E::variable(n); }

/// @brief Shorthand: binary op
static std::unique_ptr<ExprNode> binOp(const std::string& op,
                                        std::unique_ptr<ExprNode> l,
                                        std::unique_ptr<ExprNode> r)
{
    return E::binaryOp(op, std::move(l), std::move(r));
}

/// @brief Shorthand: unary function
static std::unique_ptr<ExprNode> fn(const std::string& name,
                                     std::unique_ptr<ExprNode> arg)
{
    return E::unaryOp(name, std::move(arg));
}

// ---------------------------------------------------------------------------
// createAll
// ---------------------------------------------------------------------------

std::vector<FormulaDefinition> PhysicsTemplates::createAll()
{
    std::vector<FormulaDefinition> all;
    all.push_back(createAerodynamicDrag());
    all.push_back(createStokesDrag());
    all.push_back(createWindDeformation());
    all.push_back(createFresnelSchlick());
    all.push_back(createBeerLambert());
    all.push_back(createGerstnerWave());
    all.push_back(createBuoyancy());
    all.push_back(createCausticDepthFade());
    all.push_back(createWaterAbsorption());
    all.push_back(createPolynomialDistanceFalloff());
    all.push_back(createExponentialFog());
    all.push_back(createHookeSpring());
    all.push_back(createCoulombFriction());
    all.push_back(createTerminalVelocity());
    all.push_back(createWetDarkening());
    // PBR Lighting
    all.push_back(createGGXDistribution());
    all.push_back(createSchlickGeometry());
    all.push_back(createGgxDistributionParam());
    all.push_back(createSmithGgxVisibility());
    all.push_back(createFresnelSchlickF0());
    all.push_back(createFresnelSchlickMetallic());
    all.push_back(createACESTonemap());
    all.push_back(createSpotConeFalloff());
    // Animation
    all.push_back(createEaseInSine());
    all.push_back(createFastNegExp());
    // Post-Processing
    all.push_back(createBloomThreshold());
    all.push_back(createBloomKneeQuadratic());
    all.push_back(createVignette());
    // Camera
    all.push_back(createExposureEV());
    all.push_back(createDofCoC());
    // Terrain
    all.push_back(createHeightBlend());
    all.push_back(createThermalErosion());
    // Path tracing (DOOM_Ants Workbench requests, 3D_E-0006..0010)
    all.push_back(createCosineHemispherePdf());
    all.push_back(createGgxVndfPdf());
    all.push_back(createMisPowerHeuristic());
    all.push_back(createTemporalAlpha());
    all.push_back(createEdgeStoppingDepth());
    all.push_back(createEdgeStoppingNormal());
    all.push_back(createEdgeStoppingLuminance());
    all.push_back(createAdaptiveSampleCount());
    all.push_back(createRrSurvival());
    all.push_back(createSrgbToLinear());
    all.push_back(createLinearToSrgb());
    return all;
}

// ---------------------------------------------------------------------------
// Wind formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createAerodynamicDrag()
{
    // F_scalar = 0.5 * Cd * rho * A * vDotN
    // (vec3 direction handled by caller multiplying by surface normal)
    // The wind's drag, which is linear in speed. The physical law has the speed
    // squared, so the two agree at 1 m/s and the result's unit is kg/s, not N.
    FormulaDefinition def;
    def.name = "aerodynamic_drag";
    def.category = "wind";
    def.description = "Wind drag on a surface panel, linear in speed. Multiply by the "
                      "surface normal for the engine's wind force, or by the speed "
                      "for the physical drag force in newtons.";
    def.inputs = {
        {"vDotN",       VT::FLOAT, "m/s",   0.0f},
        {"surfaceArea", VT::FLOAT, "m2",    1.0f},
        {"airDensity",  VT::FLOAT, "kg/m3", 1.225f}
    };
    def.output = {VT::FLOAT, "kg/s"};
    def.coefficients = {{"Cd", 0.47f}};

    // 0.5 * Cd * airDensity * surfaceArea * vDotN
    def.expressions[QT::FULL] =
        binOp("*", lit(0.5f),
            binOp("*", var("Cd"),
                binOp("*", var("airDensity"),
                    binOp("*", var("surfaceArea"), var("vDotN")))));

    def.source = "Matches EnvironmentForces::getWindForce; cloth_simulator.cpp leaves out airDensity";
    return def;
}

FormulaDefinition PhysicsTemplates::createStokesDrag()
{
    // F = 6 * pi * mu * r * v  (low Reynolds number)
    FormulaDefinition def;
    def.name = "stokes_drag";
    def.category = "wind";
    def.description = "Stokes drag for small spherical particles at low Reynolds number. "
                      "Valid for dust, rain drops, small debris.";
    def.inputs = {
        {"velocity", VT::FLOAT, "m/s", 0.0f},
        {"radius",   VT::FLOAT, "m",   0.001f}
    };
    def.output = {VT::FLOAT, "N"};
    def.coefficients = {{"mu", 1.81e-5f}};  // Dynamic viscosity of air at 20C

    // 6 * pi * mu * radius * velocity
    // pi ~ 3.14159265
    def.expressions[QT::FULL] =
        binOp("*", lit(6.0f),
            binOp("*", lit(3.14159265f),
                binOp("*", var("mu"),
                    binOp("*", var("radius"), var("velocity")))));

    // APPROXIMATE: precomputed 6*pi ~ 18.85 — avoids two multiplies.
    // mu * radius * velocity * 18.85
    def.expressions[QT::APPROXIMATE] =
        binOp("*", var("mu"),
            binOp("*", var("radius"),
                binOp("*", var("velocity"), lit(18.85f))));

    def.source = "Stokes' law (1851); valid for Re < 1";
    return def;
}

FormulaDefinition PhysicsTemplates::createWindDeformation()
{
    // bend = windSpeed * flexibility * height^2
    FormulaDefinition def;
    def.name = "wind_deformation";
    def.category = "wind";
    def.description = "Wind-driven bending displacement for vegetation. "
                      "Height-squared gives realistic base-anchored deformation.";
    def.inputs = {
        {"windSpeed",   VT::FLOAT, "m/s", 1.0f},
        {"flexibility", VT::FLOAT, "",    1.0f},
        {"height",      VT::FLOAT, "m",   1.0f}
    };
    def.output = {VT::FLOAT, "m"};

    // windSpeed * flexibility * height^2
    def.expressions[QT::FULL] =
        binOp("*", var("windSpeed"),
            binOp("*", var("flexibility"),
                binOp("pow", var("height"), lit(2.0f))));

    def.source = "GPU Gems 3 Ch.6 vegetation animation";
    return def;
}

// ---------------------------------------------------------------------------
// Water formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createFresnelSchlick()
{
    // R = F0 + (1 - F0) * (1 - cosTheta)^5
    FormulaDefinition def;
    def.name = "fresnel_schlick";
    def.category = "water";
    def.description = "Schlick approximation of Fresnel reflectance. "
                      "F0=0.02 for water (n=1.33).";
    def.inputs = {
        {"cosTheta", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"F0", 0.02f}};

    // F0 + (1 - F0) * (1 - cosTheta)^5
    def.expressions[QT::FULL] =
        binOp("+", var("F0"),
            binOp("*",
                binOp("-", lit(1.0f), var("F0")),
                binOp("pow",
                    binOp("-", lit(1.0f), var("cosTheta")),
                    lit(5.0f))));

    // APPROXIMATE: power of 3 instead of 5 — less dramatic grazing angle
    // but avoids the full quintic evaluation. Visually ~95% identical.
    def.expressions[QT::APPROXIMATE] =
        binOp("+", var("F0"),
            binOp("*",
                binOp("-", lit(1.0f), var("F0")),
                binOp("pow",
                    binOp("-", lit(1.0f), var("cosTheta")),
                    lit(3.0f))));

    def.source = "Schlick 1994; matches water.frag.glsl implementation";
    return def;
}

FormulaDefinition PhysicsTemplates::createBeerLambert()
{
    // I = I0 * exp(-alpha * depth)
    FormulaDefinition def;
    def.name = "beer_lambert";
    def.category = "water";
    def.description = "Beer-Lambert absorption law. Models exponential light "
                      "attenuation through a medium (water, fog).";
    def.inputs = {
        {"I0",    VT::FLOAT, "",  1.0f},
        {"depth", VT::FLOAT, "m", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"alpha", 0.4f}};

    // I0 * exp(-alpha * depth)
    def.expressions[QT::FULL] =
        binOp("*", var("I0"),
            fn("exp",
                fn("negate",
                    binOp("*", var("alpha"), var("depth")))));

    // APPROXIMATE: linear falloff avoids exp() — max(1 - alpha * depth, 0)
    // Good for shallow depths; diverges at depth > 1/alpha.
    def.expressions[QT::APPROXIMATE] =
        binOp("*", var("I0"),
            binOp("max",
                binOp("-", lit(1.0f),
                    binOp("*", var("alpha"), var("depth"))),
                lit(0.0f)));

    def.source = "Beer-Lambert law; matches water.frag.glsl absorption";
    return def;
}

FormulaDefinition PhysicsTemplates::createGerstnerWave()
{
    // y = amplitude * sin(k * x - omega * t + phase)
    FormulaDefinition def;
    def.name = "gerstner_wave";
    def.category = "water";
    def.description = "Single Gerstner wave displacement (vertical component). "
                      "Sum multiple waves for realistic water surface.";
    def.inputs = {
        {"x",     VT::FLOAT, "m", 0.0f},
        {"t",     VT::FLOAT, "s", 0.0f}
    };
    def.output = {VT::FLOAT, "m"};
    def.coefficients = {
        {"amplitude", 0.5f},
        {"k",         1.0f},
        {"omega",     1.0f},
        {"phase",     0.0f}
    };

    // amplitude * sin(k * x - omega * t + phase)
    def.expressions[QT::FULL] =
        binOp("*", var("amplitude"),
            fn("sin",
                binOp("+",
                    binOp("-",
                        binOp("*", var("k"), var("x")),
                        binOp("*", var("omega"), var("t"))),
                    var("phase"))));

    // APPROXIMATE: use cos() for the derivative-like shape, scaled.
    // amplitude * cos(k * x - omega * t + phase) produces a phase-shifted
    // version that's visually similar for surface animation. On many GPUs
    // sin/cos are the same cost, but this tier exists for the workbench
    // to curve-fit a polynomial replacement. The real win is a LUT tier.
    def.expressions[QT::APPROXIMATE] =
        binOp("*", var("amplitude"),
            fn("cos",
                binOp("+",
                    binOp("-",
                        binOp("*", var("k"), var("x")),
                        binOp("*", var("omega"), var("t"))),
                    var("phase"))));

    def.source = "Gerstner wave equation; matches water_surface.h Wave config";
    return def;
}

FormulaDefinition PhysicsTemplates::createBuoyancy()
{
    // F = fluidDensity * submergedVolume * g
    FormulaDefinition def;
    def.name = "buoyancy";
    def.category = "water";
    def.description = "Archimedes buoyancy force magnitude. Returns upward force "
                      "on a partially or fully submerged object.";
    def.inputs = {
        {"fluidDensity",   VT::FLOAT, "kg/m3", 997.0f},
        {"submergedVolume", VT::FLOAT, "m3",    1.0f}
    };
    def.output = {VT::FLOAT, "N"};
    def.coefficients = {{"g", 9.81f}};

    // fluidDensity * submergedVolume * g
    def.expressions[QT::FULL] =
        binOp("*", var("fluidDensity"),
            binOp("*", var("submergedVolume"), var("g")));

    def.source = "Archimedes' principle; matches environment_forces.cpp buoyancy";
    return def;
}

FormulaDefinition PhysicsTemplates::createCausticDepthFade()
{
    // fade = 1 - t^2 * (3 - 2t), with t = saturate(depth / maxDepth)
    // Caustics intensity fades with depth below the water surface. FULL matches
    // the smoothstep in scene.frag.glsl; APPROXIMATE is linear, 1 - t.
    FormulaDefinition def;
    def.name = "caustic_depth_fade";
    def.category = "water";
    def.description = "Caustic intensity fade with depth below water surface. "
                      "Returns 1.0 at surface, 0.0 at maxDepth.";
    def.inputs = {
        {"depth",    VT::FLOAT, "m", 0.0f},
        {"maxDepth", VT::FLOAT, "m", 5.0f}
    };
    def.output = {VT::FLOAT, ""};

    // FULL: smoothstep-like — t = saturate(depth/maxDepth), result = 1 - t*t*(3-2*t)
    // We express: t = saturate(depth / maxDepth)
    //             fade = 1 - t * t * (3 - 2 * t)
    auto t = fn("saturate", binOp("/", var("depth"), var("maxDepth")));
    auto t2 = fn("saturate", binOp("/", var("depth"), var("maxDepth")));
    auto t3 = fn("saturate", binOp("/", var("depth"), var("maxDepth")));
    def.expressions[QT::FULL] =
        binOp("-", lit(1.0f),
            binOp("*",
                binOp("*", std::move(t), std::move(t2)),
                binOp("-", lit(3.0f),
                    binOp("*", lit(2.0f), std::move(t3)))));

    // APPROXIMATE: simple linear — saturate(1 - depth / maxDepth)
    def.expressions[QT::APPROXIMATE] =
        fn("saturate",
            binOp("-", lit(1.0f),
                binOp("/", var("depth"), var("maxDepth"))));

    def.source = "Matches scene.frag.glsl smoothstep(0, 5, depthBelowWater) depth fade";
    return def;
}

FormulaDefinition PhysicsTemplates::createWaterAbsorption()
{
    // Per-channel Beer-Lambert with water-specific absorption coefficients.
    // In the shader, this is applied per-channel (R, G, B), but the formula
    // library represents the scalar version. The shader applies it 3 times
    // with different alpha values.
    //
    // result = exp(-absorptionCoeff * thickness)
    FormulaDefinition def;
    def.name = "water_absorption";
    def.category = "water";
    def.description = "Per-channel water light absorption (Beer-Lambert). "
                      "Red light absorbed fastest (0.4), green medium (0.2), "
                      "blue slowest (0.1). Apply per-channel in shader.";
    def.inputs = {
        {"thickness",       VT::FLOAT, "m", 0.0f},
        {"absorptionCoeff", VT::FLOAT, "",  0.4f}
    };
    def.output = {VT::FLOAT, ""};

    // FULL: exp(-absorptionCoeff * thickness)
    def.expressions[QT::FULL] =
        fn("exp",
            fn("negate",
                binOp("*", var("absorptionCoeff"), var("thickness"))));

    // APPROXIMATE: max(1 - absorptionCoeff * thickness, 0) — linear falloff
    def.expressions[QT::APPROXIMATE] =
        binOp("max",
            binOp("-", lit(1.0f),
                binOp("*", var("absorptionCoeff"), var("thickness"))),
            lit(0.0f));

    def.source = "Beer-Lambert with water-specific coefficients from water.frag.glsl";
    return def;
}

// ---------------------------------------------------------------------------
// Lighting formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createPolynomialDistanceFalloff()
{
    // atten = 1 / (constant + linear*d + quadratic*d^2), as scene.frag.glsl
    // lights points and spots. Not physical inverse-square: that is
    // 1/d^2 alone, which this matches in shape only at large d.
    FormulaDefinition def;
    def.name = "polynomial_distance_falloff";
    def.category = "lighting";
    def.description = "Light attenuation with configurable constant, linear, and "
                      "quadratic terms (the classic fixed-function OpenGL model). "
                      "Not physical inverse-square falloff.";
    def.inputs = {
        {"distance", VT::FLOAT, "m", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"constant",  1.0f},
        {"linear",    0.09f},
        {"quadratic", 0.032f}
    };

    // 1 / (constant + linear * d + quadratic * d^2)
    def.expressions[QT::FULL] =
        binOp("/", lit(1.0f),
            binOp("+", var("constant"),
                binOp("+",
                    binOp("*", var("linear"), var("distance")),
                    binOp("*", var("quadratic"),
                        binOp("pow", var("distance"), lit(2.0f))))));

    // APPROXIMATE: drop the linear term — 1 / (constant + quadratic * d^2).
    // Saves one multiply-add per light per pixel. Slightly sharper falloff
    // near the light but identical asymptotic behavior.
    def.expressions[QT::APPROXIMATE] =
        binOp("/", lit(1.0f),
            binOp("+", var("constant"),
                binOp("*", var("quadratic"),
                    binOp("pow", var("distance"), lit(2.0f)))));

    def.source = "Standard OpenGL attenuation; matches scene.frag.glsl";
    return def;
}

FormulaDefinition PhysicsTemplates::createExponentialFog()
{
    // visibility = exp(-density * distance)
    FormulaDefinition def;
    def.name = "exponential_fog";
    def.category = "lighting";
    def.description = "Exponential fog visibility factor. Returns [0,1] where "
                      "0 is fully fogged and 1 is fully clear.";
    def.inputs = {
        {"distance", VT::FLOAT, "m", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"density", 0.01f}};

    // exp(-density * distance)
    def.expressions[QT::FULL] =
        fn("exp",
            fn("negate",
                binOp("*", var("density"), var("distance"))));

    // APPROXIMATE: linear falloff — max(1 - density * distance, 0).
    // Avoids exp() entirely. Good for short distances; diverges at
    // distance > 1/density where exp() approaches zero but linear goes negative.
    def.expressions[QT::APPROXIMATE] =
        binOp("max",
            binOp("-", lit(1.0f),
                binOp("*", var("density"), var("distance"))),
            lit(0.0f));

    def.source = "Exponential fog model; common in real-time rendering";
    return def;
}

// ---------------------------------------------------------------------------
// Physics formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createHookeSpring()
{
    // F = -k * (x - restLength)
    FormulaDefinition def;
    def.name = "hooke_spring";
    def.category = "physics";
    def.description = "Hooke's law spring force. Negative sign indicates "
                      "restoring force toward rest length.";
    def.inputs = {
        {"x",          VT::FLOAT, "m", 0.0f},
        {"restLength", VT::FLOAT, "m", 1.0f}
    };
    def.output = {VT::FLOAT, "N"};
    def.coefficients = {{"k", 100.0f}};

    // -k * (x - restLength)
    def.expressions[QT::FULL] =
        fn("negate",
            binOp("*", var("k"),
                binOp("-", var("x"), var("restLength"))));

    // APPROXIMATE: linearized for small displacements — k * abs(x - restLength).
    // Drops the negate (always positive magnitude). Caller applies direction.
    def.expressions[QT::APPROXIMATE] =
        binOp("*", var("k"),
            fn("abs",
                binOp("-", var("x"), var("restLength"))));

    def.source = "Hooke's law; used in cloth XPBD solver distance constraints";
    return def;
}

FormulaDefinition PhysicsTemplates::createCoulombFriction()
{
    // Ft_clamped = min(Ft, mu * Fn)
    FormulaDefinition def;
    def.name = "coulomb_friction";
    def.category = "physics";
    def.description = "Coulomb friction model. Clamps tangential force to "
                      "mu * normal_force. Returns the clamped tangential force.";
    def.inputs = {
        {"Ft", VT::FLOAT, "N", 0.0f},
        {"Fn", VT::FLOAT, "N", 0.0f}
    };
    def.output = {VT::FLOAT, "N"};
    def.coefficients = {{"mu", 0.5f}};

    // min(Ft, mu * Fn)
    def.expressions[QT::FULL] =
        binOp("min", var("Ft"),
            binOp("*", var("mu"), var("Fn")));

    def.source = "Coulomb friction; matches cloth_simulator.h friction model";
    return def;
}

FormulaDefinition PhysicsTemplates::createTerminalVelocity()
{
    // v_t = sqrt(2 * m * g / (rho * A * Cd))
    FormulaDefinition def;
    def.name = "terminal_velocity";
    def.category = "physics";
    def.description = "Terminal velocity of a falling object in a fluid. "
                      "Balances gravitational and drag forces.";
    def.inputs = {
        {"mass",       VT::FLOAT, "kg",    1.0f},
        {"area",       VT::FLOAT, "m2",    1.0f},
        {"airDensity", VT::FLOAT, "kg/m3", 1.225f}
    };
    def.output = {VT::FLOAT, "m/s"};
    def.coefficients = {
        {"g",  9.81f},
        {"Cd", 0.47f}
    };

    // sqrt(2 * mass * g / (airDensity * area * Cd))
    def.expressions[QT::FULL] =
        fn("sqrt",
            binOp("/",
                binOp("*", lit(2.0f),
                    binOp("*", var("mass"), var("g"))),
                binOp("*", var("airDensity"),
                    binOp("*", var("area"), var("Cd")))));

    def.source = "Derived from drag equation equilibrium with gravity";
    return def;
}

// ---------------------------------------------------------------------------
// Material formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createWetDarkening()
{
    // darkenedAlbedo = albedo * (1 - wetness * darkFactor)
    FormulaDefinition def;
    def.name = "wet_darkening";
    def.category = "material";
    def.description = "Wet surface albedo darkening. Wet surfaces appear darker "
                      "due to total internal reflection trapping light.";
    def.inputs = {
        {"albedo",  VT::FLOAT, "", 1.0f},
        {"wetness", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"darkFactor", 0.5f}};

    // albedo * (1 - wetness * darkFactor)
    def.expressions[QT::FULL] =
        binOp("*", var("albedo"),
            binOp("-", lit(1.0f),
                binOp("*", var("wetness"), var("darkFactor"))));

    // APPROXIMATE: the same expression. It has no term to drop, and it reads
    // darkFactor because presets change it.
    def.expressions[QT::APPROXIMATE] = def.expressions[QT::FULL]->clone();

    def.source = "Common PBR technique; physically based on Snell/Fresnel at water-surface interface";
    return def;
}

// ---------------------------------------------------------------------------
// PBR Lighting formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createGGXDistribution()
{
    // GGX / Trowbridge-Reitz Normal Distribution Function:
    // D = alpha^2 / (PI * (NdotH^2 * (alpha^2 - 1) + 1)^2)
    // where alpha = roughness^2 (passed as coefficient).
    FormulaDefinition def;
    def.name = "ggx_distribution";
    def.category = "lighting";
    def.description = "GGX / Trowbridge-Reitz normal distribution function (NDF). "
                      "Core of the Cook-Torrance specular BRDF. alpha = roughness^2.";
    def.inputs = {
        {"NdotH", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"alpha", 0.25f}};  // roughness=0.5 => alpha=0.25

    // alpha^2 / (PI * (NdotH^2 * (alpha^2 - 1) + 1)^2)
    auto alpha2 = binOp("pow", var("alpha"), lit(2.0f));
    auto NdotH2 = binOp("pow", var("NdotH"), lit(2.0f));
    auto alpha2b = binOp("pow", var("alpha"), lit(2.0f));
    auto denom_inner = binOp("+",
        binOp("*", std::move(NdotH2),
            binOp("-", std::move(alpha2b), lit(1.0f))),
        lit(1.0f));
    auto denom = binOp("*", lit(3.14159265f),
        binOp("pow", std::move(denom_inner), lit(2.0f)));

    def.expressions[QT::FULL] = binOp("/", std::move(alpha2), std::move(denom));

    def.source = "GGX (Trowbridge-Reitz 1975, Walter et al. 2007); "
                 "matches scene.frag.glsl distributionGGX()";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createSchlickGeometry()
{
    // Schlick-GGX geometry function (one side):
    // G1 = NdotV / (NdotV * (1 - k) + k)
    // For direct lighting: k = (roughness + 1)^2 / 8
    // For IBL: k = roughness^2 / 2
    // Here k is a coefficient so both variants can be studied.
    FormulaDefinition def;
    def.name = "schlick_geometry";
    def.category = "lighting";
    def.description = "Schlick-GGX geometry function (one side of Smith's method). "
                      "k=(roughness+1)^2/8 for direct, k=roughness^2/2 for IBL.";
    def.inputs = {
        {"NdotV", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"k", 0.125f}};  // the IBL form at roughness 0.5: 0.5^2/2

    // NdotV / (NdotV * (1 - k) + k)
    def.expressions[QT::FULL] =
        binOp("/", var("NdotV"),
            binOp("+",
                binOp("*", var("NdotV"),
                    binOp("-", lit(1.0f), var("k"))),
                var("k")));

    // APPROXIMATE: for k close to 0 (smooth surfaces), G1 ≈ 1.
    // For rough surfaces, a linear approximation: NdotV / (NdotV + k - NdotV*k)
    // simplifies to the same thing — the full formula is already cheap.
    // Instead, offer a clamped version that avoids the division:
    // G1 ≈ saturate(NdotV * (1/k - 1) + 1) — rearranged to avoid div by varying NdotV.
    // Actually, the original is already a single division. Keep FULL only — this formula
    // is here for visualization and curve-fitting, not further simplification.

    def.source = "Schlick 1994, applied to GGX (Karis 2013); "
                 "matches scene.frag.glsl geometrySchlickGGX()";
    def.accuracy = 1.0f;
    return def;
}

// The four templates below take roughness and F0 as INPUTS, not
// coefficients: the export inlines coefficients as constants, and a shader
// reading roughness and F0 per pixel needs them as function parameters.
// Added for DOOM_Ants (3D_E-0813). The fixed-coefficient versions above stay.

FormulaDefinition PhysicsTemplates::createGgxDistributionParam()
{
    // D = alpha^2 / (PI * (NdotH^2 * (alpha^2 - 1) + 1)^2), alpha = roughness^2.
    // Same formula as ggx_distribution, with alpha an input.
    FormulaDefinition def;
    def.name = "ggx_distribution_param";
    def.category = "lighting";
    def.description = "GGX / Trowbridge-Reitz NDF with alpha as an input: "
                      "D(NdotH, alpha), alpha = roughness^2.";
    def.inputs = {
        {"NdotH", VT::FLOAT, "", 1.0f},
        {"alpha", VT::FLOAT, "", 0.25f}
    };
    def.output = {VT::FLOAT, ""};

    const auto alpha2 = [] { return binOp("*", var("alpha"), var("alpha")); };
    auto inner = binOp("+",
        binOp("*", binOp("*", var("NdotH"), var("NdotH")),
            binOp("-", alpha2(), lit(1.0f))),
        lit(1.0f));
    auto innerCopy = inner->clone();
    auto denom = binOp("*", lit(3.14159265f),
        binOp("*", std::move(innerCopy), std::move(inner)));
    // '/' codegens to safeDiv: alpha = 0 at NdotH = 1 gives 0, not NaN.
    def.expressions[QT::FULL] = binOp("/", alpha2(), std::move(denom));

    def.source = "GGX (Trowbridge-Reitz 1975, Walter et al. 2007)";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createSmithGgxVisibility()
{
    // Height-correlated Smith GGX visibility (Heitz 2014, Eq. 99):
    //   V = 0.5 / (NdotL * sqrt(NdotV^2 (1 - a2) + a2)
    //            + NdotV * sqrt(NdotL^2 (1 - a2) + a2)),  a2 = alpha^2
    // V = G2 / (4 NdotV NdotL): the Cook-Torrance denominator is INCLUDED,
    // so specular = D * V * F with no further divide.
    FormulaDefinition def;
    def.name = "smith_ggx_visibility";
    def.category = "lighting";
    def.description = "Height-correlated Smith GGX visibility V(NdotV, NdotL, alpha), "
                      "alpha = roughness^2. Includes 1/(4 NdotV NdotL): "
                      "specular = D * V * F.";
    def.inputs = {
        {"NdotV", VT::FLOAT, "", 1.0f},
        {"NdotL", VT::FLOAT, "", 1.0f},
        {"alpha", VT::FLOAT, "", 0.25f}
    };
    def.output = {VT::FLOAT, ""};

    const auto alpha2 = [] { return binOp("*", var("alpha"), var("alpha")); };
    const auto lambda = [&](const char* n) {
        return fn("sqrt", binOp("+",
            binOp("*", binOp("*", var(n), var(n)),
                binOp("-", lit(1.0f), alpha2())),
            alpha2()));
    };
    auto denom = binOp("+",
        binOp("*", var("NdotL"), lambda("NdotV")),
        binOp("*", var("NdotV"), lambda("NdotL")));
    // safeDiv: both cosines 0 gives 0, not NaN.
    def.expressions[QT::FULL] = binOp("/", lit(0.5f), std::move(denom));

    // APPROXIMATE (Hammon 2017): 0.5 / mix(2 NdotL NdotV, NdotL + NdotV, alpha).
    // No square roots.
    const auto twoLV = [] {
        return binOp("*", lit(2.0f), binOp("*", var("NdotL"), var("NdotV")));
    };
    auto mixed = binOp("+", twoLV(),
        binOp("*",
            binOp("-", binOp("+", var("NdotL"), var("NdotV")), twoLV()),
            var("alpha")));
    def.expressions[QT::APPROXIMATE] = binOp("/", lit(0.5f), std::move(mixed));

    def.source = "Heitz, 'Understanding the Masking-Shadowing Function in "
                 "Microfacet-Based BRDFs', JCGT 3(2) 2014; approximation: "
                 "Hammon, 'PBR Diffuse Lighting for GGX+Smith Microsurfaces', GDC 2017";
    def.accuracy = 1.0f;
    return def;
}

namespace
{
// F0 + (1 - F0) * (1 - cosTheta)^power, F0 an input named f0.
std::unique_ptr<ExprNode> schlickWithF0Input(float power)
{
    return binOp("+", var("f0"),
        binOp("*",
            binOp("-", lit(1.0f), var("f0")),
            binOp("pow", binOp("-", lit(1.0f), var("cosTheta")), lit(power))));
}
} // namespace

FormulaDefinition PhysicsTemplates::createFresnelSchlickF0()
{
    FormulaDefinition def;
    def.name = "fresnel_schlick_f0";
    def.category = "lighting";
    def.description = "Schlick Fresnel with F0 as an input: F(cosTheta, f0).";
    def.inputs = {
        {"cosTheta", VT::FLOAT, "", 1.0f},
        {"f0",       VT::FLOAT, "", 0.04f}
    };
    def.output = {VT::FLOAT, ""};
    def.expressions[QT::FULL] = schlickWithF0Input(5.0f);
    def.source = "Schlick 1994";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createFresnelSchlickMetallic()
{
    // Same formula per colour channel: a metal's F0 is its albedo, so F0 is
    // a vec3. Only the (1 - cosTheta)^5 term is scalar, so the expression is
    // valid GLSL and C++ (glm) with f0 a vec3. The evaluator is scalar: it
    // computes one channel, which is the same formula.
    FormulaDefinition def;
    def.name = "fresnel_schlick_metallic";
    def.category = "lighting";
    def.description = "Schlick Fresnel with a colour F0: F(cosTheta, f0) for a "
                      "vec3 f0, e.g. mix(vec3(0.04), albedo, metallic).";
    def.inputs = {
        {"cosTheta", VT::FLOAT, "", 1.0f},
        {"f0",       VT::VEC3,  "", 0.04f}
    };
    def.output = {VT::VEC3, ""};
    def.expressions[QT::FULL] = schlickWithF0Input(5.0f);
    def.source = "Schlick 1994; F0 from albedo per the metallic workflow "
                 "(Karis 2013)";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createACESTonemap()
{
    // ACES filmic tone mapping curve:
    // f(x) = (x * (2.51*x + 0.03)) / (x * (2.43*x + 0.59) + 0.14)
    // Constants from Krzysztof Narkowicz's ACES fit.
    FormulaDefinition def;
    def.name = "aces_tonemap";
    def.category = "rendering";
    def.description = "ACES filmic tone mapping curve (Narkowicz fit). Maps HDR "
                      "radiance to [0,1] LDR with film-like shoulder and toe.";
    def.inputs = {
        {"x", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"a", 2.51f},
        {"b", 0.03f},
        {"c", 2.43f},
        {"d", 0.59f},
        {"e", 0.14f}
    };

    // (x * (a*x + b)) / (x * (c*x + d) + e)
    def.expressions[QT::FULL] =
        binOp("/",
            binOp("*", var("x"),
                binOp("+",
                    binOp("*", var("a"), var("x")),
                    var("b"))),
            binOp("+",
                binOp("*", var("x"),
                    binOp("+",
                        binOp("*", var("c"), var("x")),
                        var("d"))),
                var("e")));

    // APPROXIMATE: Reinhard tone mapping — x / (x + 1).
    // Much simpler (1 add + 1 div), no shoulder/toe shaping but preserves
    // the basic HDR-to-LDR compression. Good for low-quality render targets.
    def.expressions[QT::APPROXIMATE] =
        binOp("/", var("x"),
            binOp("+", var("x"), lit(1.0f)));

    def.source = "Narkowicz 2015 ACES fit; matches scene.frag.glsl acesToneMap(). "
                 "APPROXIMATE = Reinhard 2002";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createSpotConeFalloff()
{
    // Spot light cone intensity falloff:
    // intensity = saturate((theta - outerCutoff) / max(innerCutoff - outerCutoff, 0.001))
    // theta = dot(lightDir, spotDir) (cosine of angle to spot center).
    // The 0.001 floor is scene.frag.glsl's: equal cutoffs give a hard edge.
    FormulaDefinition def;
    def.name = "spot_cone_falloff";
    def.category = "lighting";
    def.description = "Spot light cone intensity falloff. Returns 1.0 inside the "
                      "inner cone, 0.0 outside the outer cone, smooth blend between.";
    def.inputs = {
        {"theta", VT::FLOAT, "", 0.95f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"innerCutoff", 0.9659f},  // cos(15 degrees)
        {"outerCutoff", 0.9063f}   // cos(25 degrees)
    };

    auto coneT = []()
    {
        return fn("saturate",
            binOp("/",
                binOp("-", var("theta"), var("outerCutoff")),
                binOp("max",
                    binOp("-", var("innerCutoff"), var("outerCutoff")),
                    lit(0.001f))));
    };

    def.expressions[QT::FULL] = coneT();

    // APPROXIMATE: smoothstep-like blend for softer edges.
    // t = the FULL value; result = t * t * (3 - 2 * t)
    // This is slightly more expensive but produces smoother light edges.
    def.expressions[QT::APPROXIMATE] =
        binOp("*",
            binOp("*", coneT(), coneT()),
            binOp("-", lit(3.0f),
                binOp("*", lit(2.0f), coneT())));

    def.source = "Standard spot light model; matches scene.frag.glsl spot calculation";
    def.accuracy = 1.0f;
    return def;
}

// ---------------------------------------------------------------------------
// Animation formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createEaseInSine()
{
    // Penner easing: easeInSine(t) = 1 - cos(t * PI/2)
    // One of the few easing functions that uses trigonometry.
    FormulaDefinition def;
    def.name = "ease_in_sine";
    def.category = "animation";
    def.description = "Penner easeInSine easing function. Slow start using cosine. "
                      "Compare FULL (trig) vs APPROXIMATE (polynomial) in the workbench.";
    def.inputs = {
        {"t", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};

    // FULL: 1 - cos(t * PI/2) = 1 - cos(t * 1.5707963)
    def.expressions[QT::FULL] =
        binOp("-", lit(1.0f),
            fn("cos",
                binOp("*", var("t"), lit(1.5707963f))));

    // APPROXIMATE: the cubic 1.233*t^2 - 0.233*t^3, which is exact at t = 0
    // and t = 1. Largest error on [0, 1]: 0.022, near t = 0.74.
    // TODO: revisit via Formula Workbench — hand-set coefficients.
    def.expressions[QT::APPROXIMATE] =
        binOp("+",
            binOp("*", lit(1.233f),
                binOp("pow", var("t"), lit(2.0f))),
            binOp("*", lit(-0.233f),
                binOp("pow", var("t"), lit(3.0f))));

    def.source = "Robert Penner easing equations; matches easing.cpp easeInSine()";
    def.accuracy = 1.0f;
    return def;
}

FormulaDefinition PhysicsTemplates::createFastNegExp()
{
    // Fast negative exponential approximation used in the spring-damper system.
    // exp(-x) is called per-spring per-frame in trajectory prediction.
    FormulaDefinition def;
    def.name = "fast_neg_exp";
    def.category = "animation";
    def.description = "Negative exponential and its fast rational polynomial "
                      "approximation. Used in spring-damper trajectory prediction. "
                      "APPROXIMATE: Holden's rational polynomial (no exp() call).";
    def.inputs = {
        {"x", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};

    // FULL: exp(-x)
    def.expressions[QT::FULL] =
        fn("exp", fn("negate", var("x")));

    // APPROXIMATE: 1 / (1 + x + 0.48*x^2 + 0.235*x^3)
    // From Daniel Holden's spring-damper formulation. Avoids exp() entirely.
    // Accurate for x in [0, ~5]; diverges for large x.
    // Use the workbench fitter to optimize coefficients for your range.
    def.expressions[QT::APPROXIMATE] =
        binOp("/", lit(1.0f),
            binOp("+", lit(1.0f),
                binOp("+", var("x"),
                    binOp("+",
                        binOp("*", lit(0.48f),
                            binOp("pow", var("x"), lit(2.0f))),
                        binOp("*", lit(0.235f),
                            binOp("pow", var("x"), lit(3.0f)))))));

    def.source = "Daniel Holden 'Spring-It-On' (2020); "
                 "matches trajectory_predictor.cpp fastNegexp()";
    def.accuracy = 1.0f;
    return def;
}

// ---------------------------------------------------------------------------
// Post-Processing formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createBloomThreshold()
{
    // Soft bloom threshold extraction:
    // result = max(0, luminance - threshold) / (luminance - threshold + knee)
    // Produces a soft knee curve that avoids harsh cutoff at the threshold.
    FormulaDefinition def;
    def.name = "bloom_threshold";
    def.category = "post_processing";
    def.description = "Soft bloom threshold extraction with knee curve. "
                      "Produces smooth transition instead of hard cutoff.";
    def.inputs = {
        {"luminance", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"threshold", 1.0f},
        {"knee",      0.5f}
    };

    // max(0, luminance - threshold) / (luminance - threshold + knee)
    def.expressions[QT::FULL] =
        binOp("/",
            binOp("max", lit(0.0f),
                binOp("-", var("luminance"), var("threshold"))),
            binOp("+",
                binOp("-", var("luminance"), var("threshold")),
                var("knee")));

    // APPROXIMATE: hard threshold — max(0, luminance - threshold).
    // Cheaper but produces a harsh cutoff at the threshold boundary.
    def.expressions[QT::APPROXIMATE] =
        binOp("max", lit(0.0f),
            binOp("-", var("luminance"), var("threshold")));

    def.source = "Soft bloom knee from Karis 2014 (UE4 bloom); common in post-processing";
    return def;
}

FormulaDefinition PhysicsTemplates::createBloomKneeQuadratic()
{
    // Quadratic soft-knee bloom extract WEIGHT (multiplied into the colour):
    //   soft = clamp(peak - threshold + knee, 0, 2*knee)^2 / (4*knee + 1e-4)
    //   w    = max(soft, peak - threshold) / max(peak, 1e-4)
    // peak is max(r, g, b) of scene radiance. Below threshold - knee nothing
    // blooms; across the knee the curve rises quadratically, meeting the
    // linear (peak - threshold) branch at threshold + knee. The 1e-4 terms
    // guard knee = 0 and black pixels. Added for DOOM_Ants, whose
    // bloom_extract_raster.comp and bloom_extract_rt.comp carry it, so the
    // two copies can be one Workbench export.
    FormulaDefinition def;
    def.name = "bloom_knee_quadratic";
    def.category = "post_processing";
    def.description = "Quadratic soft-knee bloom extract weight: a colour "
                      "multiplier, 0 below the knee, (peak-threshold)/peak above it.";
    // threshold and knee are INPUTS, not coefficients: the export inlines
    // coefficients as constants, and a caller picking them at runtime from
    // presets (DOOM_Ants' kBloomPresets) needs them as function parameters.
    def.inputs = {
        {"peak",      VT::FLOAT, "", 1.0f},
        {"threshold", VT::FLOAT, "", 1.0f},
        {"knee",      VT::FLOAT, "", 0.5f}
    };
    def.output = {VT::FLOAT, ""};

    const auto over = [] { return binOp("-", var("peak"), var("threshold")); };
    const auto safePeak = [] { return binOp("max", var("peak"), lit(1e-4f)); };

    // clamp(x, 0, 2k) has no node of its own: min(max(x, 0), 2k).
    auto knee = binOp("min",
        binOp("max", binOp("+", over(), var("knee")), lit(0.0f)),
        binOp("*", lit(2.0f), var("knee")));
    // Copy before the move: argument evaluation order is unspecified, so
    // clone() and std::move(knee) in one call could run move-first.
    auto kneeCopy = knee->clone();
    auto kneeSq = binOp("*", std::move(kneeCopy), std::move(knee));
    auto soft = binOp("/", std::move(kneeSq),
        binOp("+", binOp("*", lit(4.0f), var("knee")), lit(1e-4f)));

    def.expressions[QT::FULL] =
        binOp("/", binOp("max", std::move(soft), over()), safePeak());

    // APPROXIMATE: hard threshold, no knee.
    def.expressions[QT::APPROXIMATE] =
        binOp("/", binOp("max", lit(0.0f), over()), safePeak());

    def.source = "Quadratic soft knee (Unity/UE post-processing bloom prefilter); "
                 "form as shipped in DOOM_Ants bloom_extract_*.comp";
    return def;
}

FormulaDefinition PhysicsTemplates::createVignette()
{
    // Radial vignette darkening:
    // result = 1 - intensity * pow(distance, falloff)
    // distance is radial distance from center [0,1].
    FormulaDefinition def;
    def.name = "vignette";
    def.category = "post_processing";
    def.description = "Radial vignette darkening effect. Returns a multiplier "
                      "[0,1] that darkens pixels further from screen center.";
    def.inputs = {
        {"distance", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"intensity", 0.5f},
        {"falloff",   2.0f}
    };

    // 1 - intensity * pow(distance, falloff)
    def.expressions[QT::FULL] =
        binOp("-", lit(1.0f),
            binOp("*", var("intensity"),
                binOp("pow", var("distance"), var("falloff"))));

    // APPROXIMATE: linear version — max(0, 1 - intensity * distance).
    // Avoids pow() entirely; linear falloff instead of curved.
    def.expressions[QT::APPROXIMATE] =
        binOp("max", lit(0.0f),
            binOp("-", lit(1.0f),
                binOp("*", var("intensity"), var("distance"))));

    def.source = "Standard vignette post-processing effect";
    return def;
}

// ---------------------------------------------------------------------------
// Camera formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createExposureEV()
{
    // EV-based exposure multiplier:
    // result = 1 / (pow(2, ev) * 1.2)
    // where 1.2 is the middle-grey calibration coefficient.
    FormulaDefinition def;
    def.name = "exposure_ev";
    def.category = "camera";
    def.description = "EV-based exposure multiplier. Converts exposure value to a "
                      "linear multiplier for HDR rendering. 1.2 = middle-grey calibration.";
    def.inputs = {
        {"ev", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"calibration", 1.2f}};

    // 1 / (pow(2, ev) * calibration)
    def.expressions[QT::FULL] =
        binOp("/", lit(1.0f),
            binOp("*",
                binOp("pow", lit(2.0f), var("ev")),
                var("calibration")));

    // APPROXIMATE: pow(2, -ev) / calibration — the same value with a sign
    // change in place of a multiply.
    def.expressions[QT::APPROXIMATE] =
        binOp("/",
            binOp("pow", lit(2.0f), fn("negate", var("ev"))),
            var("calibration"));

    def.source = "Standard EV exposure model; matches camera exposure calculations";
    return def;
}

FormulaDefinition PhysicsTemplates::createDofCoC()
{
    // Circle of confusion diameter for depth of field:
    // CoC = abs(aperture * focalLength * (focusDistance - depth)
    //       / (depth * (focusDistance - focalLength)))
    // where aperture is the diameter of the lens opening, focalLength / fNumber.
    FormulaDefinition def;
    def.name = "dof_coc";
    def.category = "camera";
    def.description = "Circle of confusion (CoC) diameter for depth of field. "
                      "Returns the blur disk size for a given depth.";
    def.inputs = {
        {"depth", VT::FLOAT, "m", 5.0f}
    };
    def.output = {VT::FLOAT, "m"};
    def.coefficients = {
        {"fNumber",       2.8f},
        {"focalLength",   0.05f},
        {"focusDistance",  5.0f}
    };

    // Both tiers differ only in what stands for depth in the divisor.
    const auto cocWithDivisor = [](std::unique_ptr<ExprNode> depthInDivisor)
    {
        return fn("abs",
            binOp("/",
                binOp("*", binOp("/", var("focalLength"), var("fNumber")),
                    binOp("*", var("focalLength"),
                        binOp("-", var("focusDistance"), var("depth")))),
                binOp("*", std::move(depthInDivisor),
                    binOp("-", var("focusDistance"), var("focalLength")))));
    };
    def.expressions[QT::FULL] = cocWithDivisor(var("depth"));

    // APPROXIMATE: the depth in the divisor is taken as focusDistance, which
    // makes the CoC linear in depth. The error is depth / focusDistance - 1:
    // 5% where depth is 5% off focus.
    def.expressions[QT::APPROXIMATE] = cocWithDivisor(var("focusDistance"));

    def.source = "Thin-lens CoC equation; standard depth of field model";
    return def;
}

// ---------------------------------------------------------------------------
// Terrain formulas
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createHeightBlend()
{
    // Height-based texture blending (preferred over linear for terrain):
    // result = saturate((heightA - heightB + blendFactor) / blendSharpness)
    FormulaDefinition def;
    def.name = "height_blend";
    def.category = "terrain";
    def.description = "Height-based texture blending for terrain. Produces more "
                      "natural transitions than linear blending by using height data.";
    def.inputs = {
        {"heightA",     VT::FLOAT, "m", 1.0f},
        {"heightB",     VT::FLOAT, "m", 0.0f},
        {"blendFactor", VT::FLOAT, "",  0.5f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"blendSharpness", 0.1f}};

    // saturate((heightA - heightB + blendFactor) / blendSharpness)
    def.expressions[QT::FULL] =
        fn("saturate",
            binOp("/",
                binOp("+",
                    binOp("-", var("heightA"), var("heightB")),
                    var("blendFactor")),
                var("blendSharpness")));

    // APPROXIMATE: step function — (heightA + blendFactor > heightB) ? 1.0 : 0.0.
    // Cheapest possible blend; uses conditional on max(0, diff) being non-zero.
    def.expressions[QT::APPROXIMATE] =
        E::conditional(
            binOp("max", lit(0.0f),
                binOp("+",
                    binOp("-", var("heightA"), var("heightB")),
                    var("blendFactor"))),
            lit(1.0f),
            lit(0.0f));

    def.source = "Height-based blending from GPU Gems 3; common terrain rendering technique";
    return def;
}

FormulaDefinition PhysicsTemplates::createThermalErosion()
{
    // Thermal erosion sediment transfer rate:
    // transfer = erosionRate * max(0, slope - talusAngle) * dt
    FormulaDefinition def;
    def.name = "thermal_erosion";
    def.category = "terrain";
    def.description = "Thermal erosion sediment transfer rate. Models material "
                      "sliding down slopes that exceed the talus angle.";
    def.inputs = {
        {"slope", VT::FLOAT, "", 0.0f},
        {"dt",    VT::FLOAT, "s", 0.016f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {
        {"erosionRate", 0.5f},
        {"talusAngle",  0.577f}   // tan(30 degrees)
    };

    // erosionRate * max(0, slope - talusAngle) * dt
    def.expressions[QT::FULL] =
        binOp("*", var("erosionRate"),
            binOp("*",
                binOp("max", lit(0.0f),
                    binOp("-", var("slope"), var("talusAngle"))),
                var("dt")));

    // APPROXIMATE: clamped linear — erosionRate * saturate(slope - talusAngle) * dt.
    // saturate clamps to [0,1] instead of [0,inf], avoiding large values.
    def.expressions[QT::APPROXIMATE] =
        binOp("*", var("erosionRate"),
            binOp("*",
                fn("saturate",
                    binOp("-", var("slope"), var("talusAngle"))),
                var("dt")));

    def.source = "Musgrave 1989 thermal erosion model; common in procedural terrain generation";
    return def;
}

// ---------------------------------------------------------------------------
// Path-tracing formulas (DOOM_Ants Workbench requests, 3D_E-0006..0010)
//
// Scalar PDFs, denoiser weights, and colour transfer functions for an
// external Vulkan path tracer. These are reference/canonical math: the
// tunable coefficients (edge-stopping sigmas, temporal-alpha floor,
// adaptive-count gain, RR clamps) stay NAMED so the consumer can re-fit
// them against its own captured per-pixel data. The vector sample-direction
// routines (GGX-VNDF basis transform, cosine-hemisphere Malley lift) are NOT
// here — they have no coefficients to fit and need vec3 algebra the scalar
// AST can't express; the consumer keeps them as hand-written GLSL.
// See docs/research/pathtracer_formula_coverage_design.md.
// ---------------------------------------------------------------------------

FormulaDefinition PhysicsTemplates::createCosineHemispherePdf()
{
    // Diffuse-bounce solid-angle PDF: pdf = cosTheta / pi.
    FormulaDefinition def;
    def.name = "cosine_hemisphere_pdf";
    def.category = "sampling";
    def.description = "Cosine-weighted hemisphere sampling PDF for a diffuse "
                      "bounce: pdf = cosTheta / pi (1/pi encoded as a literal; "
                      "the AST has no pi constant). Upper hemisphere only — the "
                      "caller masks cosTheta < 0 (PDF is 0 there).";
    def.inputs = {
        {"cosTheta", VT::FLOAT, "", 1.0f}   // N·omega
    };
    def.output = {VT::FLOAT, ""};

    // cosTheta * (1/pi)
    def.expressions[QT::FULL] =
        binOp("*", var("cosTheta"), lit(0.31830989f));

    def.source = "Pharr, Jakob & Humphreys, Physically Based Rendering 4th ed "
                 "(2023), App. A.5.3 — pdf = cosTheta/pi.";
    return def;
}

FormulaDefinition PhysicsTemplates::createGgxVndfPdf()
{
    // PDF of the reflected direction when sampling the GGX visible-normal
    // distribution (Heitz 2018). The reflection Jacobian 1/(4|V·H|) cancels
    // the (V·H) term in D_visible, leaving pdf(L) = G1·D / (4·N·V).
    FormulaDefinition def;
    def.name = "ggx_vndf_pdf";
    def.category = "sampling";
    def.description = "GGX visible-normal (VNDF) sampling PDF of the reflected "
                      "direction: pdf(L) = G1 * D / (4 * NdotV). Reflection lobe, "
                      "single-scattering, isotropic. Supply G1 (Smith masking for "
                      "V) and D (GGX NDF at H) from the shipped schlick_geometry / "
                      "ggx_distribution templates. Roughness remap alpha = "
                      "perceptualRoughness^2 is the caller's.";
    def.inputs = {
        {"G1",    VT::FLOAT, "", 1.0f},   // Smith monodirectional masking for V
        {"D",     VT::FLOAT, "", 1.0f},   // GGX NDF value at H
        {"NdotV", VT::FLOAT, "", 1.0f}    // N·V
    };
    def.output = {VT::FLOAT, ""};

    // (G1 * D) / (4 * NdotV)  — '/' codegens to safeDiv (guards NdotV == 0)
    def.expressions[QT::FULL] =
        binOp("/",
            binOp("*", var("G1"), var("D")),
            binOp("*", lit(4.0f), var("NdotV")));

    def.source = "Heitz, 'Sampling the GGX Distribution of Visible Normals', "
                 "JCGT 7(4) 2018 (D_visible, Eq. 3); Walter et al., EGSR 2007 "
                 "(reflection Jacobian 1/(4|V·H|)).";
    return def;
}

FormulaDefinition PhysicsTemplates::createMisPowerHeuristic()
{
    // Two-strategy, single-sample MIS weight. FULL = power heuristic (beta=2);
    // APPROXIMATE = balance heuristic (beta=1, proven near-optimal baseline).
    FormulaDefinition def;
    def.name = "mis_power_heuristic";
    def.category = "sampling";
    def.description = "Multiple-importance-sampling weight for two strategies "
                      "(single sample each). FULL: power heuristic beta=2, "
                      "w = pdfA^2 / (pdfA^2 + pdfB^2). APPROXIMATE: balance "
                      "heuristic, w = pdfA / (pdfA + pdfB). The two strategies' "
                      "weights sum to 1; vanishes where pdfA is 0.";
    def.inputs = {
        {"pdfA", VT::FLOAT, "", 1.0f},
        {"pdfB", VT::FLOAT, "", 1.0f}
    };
    def.output = {VT::FLOAT, ""};

    // pdfA^2 / (pdfA^2 + pdfB^2)  — '/' codegens to safeDiv
    def.expressions[QT::FULL] =
        binOp("/",
            binOp("pow", var("pdfA"), lit(2.0f)),
            binOp("+",
                binOp("pow", var("pdfA"), lit(2.0f)),
                binOp("pow", var("pdfB"), lit(2.0f))));

    // Balance heuristic: pdfA / (pdfA + pdfB)
    def.expressions[QT::APPROXIMATE] =
        binOp("/", var("pdfA"), binOp("+", var("pdfA"), var("pdfB")));

    def.source = "Veach & Guibas, 'Optimally Combining Sampling Techniques for "
                 "Monte Carlo Rendering', SIGGRAPH '95, Eq. 14 (power), "
                 "§3.3 (balance).";
    return def;
}

FormulaDefinition PhysicsTemplates::createTemporalAlpha()
{
    // SVGF temporal EMA blend factor with a floor. At n=0 → max(aMin,1)=1
    // (full reset on a disoccluded/first sample); decays toward aMin as the
    // history grows. aMin is the consumer's choice (SVGF uses 0.2).
    FormulaDefinition def;
    def.name = "temporal_alpha";
    def.category = "denoise";
    def.description = "Temporal exponential-moving-average blend factor with a "
                      "floor: alpha = max(aMin, 1/(n+1)). n is the accumulated "
                      "history length; at n=0 alpha=1 (full reset on a "
                      "disocclusion). Re-fit aMin to taste (SVGF uses 0.2).";
    def.inputs = {
        {"n", VT::FLOAT, "", 0.0f}   // history length / accumulated frame count
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"aMin", 0.2f}};

    // max(aMin, 1/(n+1))  — '/' codegens to safeDiv
    def.expressions[QT::FULL] =
        binOp("max", var("aMin"),
            binOp("/", lit(1.0f), binOp("+", var("n"), lit(1.0f))));

    def.source = "Schied et al., 'Spatiotemporal Variance-Guided Filtering', "
                 "HPG '17, §4.1 (temporal integration; disocclusion → alpha=1).";
    return def;
}

FormulaDefinition PhysicsTemplates::createEdgeStoppingDepth()
{
    // SVGF depth edge-stopping weight w_z (Eq. 3).
    FormulaDefinition def;
    def.name = "edge_stopping_depth";
    def.category = "denoise";
    def.description = "SVGF depth edge-stopping weight: "
                      "w_z = exp(-|dz| / (sigmaZ*gradTerm + eps)). dz = "
                      "|z_p - z_q|, gradTerm = |grad(z)·(p-q)|. Re-fit sigmaZ.";
    def.inputs = {
        {"dz",       VT::FLOAT, "", 0.0f},   // |z_p - z_q|
        {"gradTerm", VT::FLOAT, "", 1.0f}    // |grad(z)·(p-q)|
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"sigmaZ", 1.0f}, {"eps", 1e-3f}};

    // exp( -dz / (sigmaZ*gradTerm + eps) )
    def.expressions[QT::FULL] =
        fn("exp",
            fn("negate",
                binOp("/", var("dz"),
                    binOp("+",
                        binOp("*", var("sigmaZ"), var("gradTerm")),
                        var("eps")))));

    def.source = "Schied et al. 2017, Eq. 3.";
    return def;
}

FormulaDefinition PhysicsTemplates::createEdgeStoppingNormal()
{
    // SVGF normal edge-stopping weight w_n (Eq. 4).
    FormulaDefinition def;
    def.name = "edge_stopping_normal";
    def.category = "denoise";
    def.description = "SVGF normal edge-stopping weight: "
                      "w_n = pow(max(0, n_p·n_q), sigmaN). Re-fit sigmaN "
                      "(paper uses 128).";
    def.inputs = {
        {"ndot", VT::FLOAT, "", 1.0f}   // n_p·n_q
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"sigmaN", 128.0f}};

    // pow( max(0, ndot), sigmaN )
    def.expressions[QT::FULL] =
        binOp("pow",
            binOp("max", lit(0.0f), var("ndot")),
            var("sigmaN"));

    def.source = "Schied et al. 2017, Eq. 4.";
    return def;
}

FormulaDefinition PhysicsTemplates::createEdgeStoppingLuminance()
{
    // SVGF luminance edge-stopping weight w_l (Eq. 5).
    FormulaDefinition def;
    def.name = "edge_stopping_luminance";
    def.category = "denoise";
    def.description = "SVGF luminance edge-stopping weight: "
                      "w_l = exp(-|dl| / (sigmaL*sqrt(gVar) + eps)). dl = "
                      "|l_p - l_q|, gVar = 3x3-Gaussian-prefiltered luminance "
                      "variance. Re-fit sigmaL (paper uses 4).";
    def.inputs = {
        {"dl",   VT::FLOAT, "", 0.0f},   // |l_p - l_q|
        {"gVar", VT::FLOAT, "", 1.0f}    // prefiltered luminance variance
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"sigmaL", 4.0f}, {"eps", 1e-3f}};

    // exp( -dl / (sigmaL*sqrt(gVar) + eps) )  — sqrt codegens to safeSqrt
    def.expressions[QT::FULL] =
        fn("exp",
            fn("negate",
                binOp("/", var("dl"),
                    binOp("+",
                        binOp("*", var("sigmaL"), fn("sqrt", var("gVar"))),
                        var("eps")))));

    def.source = "Schied et al. 2017, Eq. 5.";
    return def;
}

FormulaDefinition PhysicsTemplates::createAdaptiveSampleCount()
{
    // Variance-driven samples-per-pixel curve. ENGINE TEMPLATE, not a
    // published formula — a sensible starting curve the consumer fits to its
    // own variance/error capture.
    FormulaDefinition def;
    def.name = "adaptive_sample_count";
    def.category = "denoise";
    def.description = "Variance-driven adaptive sample count (spp): "
                      "n = clamp(floor(k*sqrt(variance) + 0.5), nMin, nMax). "
                      "Engine template, not a published formula — fit k/nMin/nMax "
                      "to captured per-pixel variance.";
    def.inputs = {
        {"variance", VT::FLOAT, "", 0.0f}
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"k", 8.0f}, {"nMin", 1.0f}, {"nMax", 16.0f}};

    // min(nMax, max(nMin, floor(k*sqrt(variance) + 0.5)))
    def.expressions[QT::FULL] =
        binOp("min", var("nMax"),
            binOp("max", var("nMin"),
                fn("floor",
                    binOp("+",
                        binOp("*", var("k"), fn("sqrt", var("variance"))),
                        lit(0.5f)))));

    def.source = "engine template — fit k/nMin/nMax to captured variance";
    return def;
}

FormulaDefinition PhysicsTemplates::createRrSurvival()
{
    // Russian-roulette survival probability. ENGINE VARIANT (max-channel +
    // two-sided clamp), explicitly NOT the PBRT luminance form.
    FormulaDefinition def;
    def.name = "rr_survival";
    def.category = "pathtrace";
    def.description = "Russian-roulette path survival probability: "
                      "p = clamp(maxThroughput, pMin, pMax). Common engine "
                      "variant (max-channel + two-sided clamp). PBRT §14.5.4 uses "
                      "luminance + a single floor q=max(0.05,1-lum). RR stays "
                      "unbiased but adds variance — apply only after early "
                      "bounces (e.g. depth > 3). Survivors rescale throughput by "
                      "1/p (caller's job). maxThroughput = max(throughput.rgb) is "
                      "a vec3 reduction outside the AST.";
    def.inputs = {
        {"maxThroughput", VT::FLOAT, "", 1.0f}   // max(throughput.r,g,b)
    };
    def.output = {VT::FLOAT, ""};
    def.coefficients = {{"pMin", 0.05f}, {"pMax", 0.95f}};

    // min(pMax, max(pMin, maxThroughput))
    def.expressions[QT::FULL] =
        binOp("min", var("pMax"),
            binOp("max", var("pMin"), var("maxThroughput")));

    def.source = "Arvo & Kirk, 'Particle Transport and Image Synthesis', "
                 "SIGGRAPH '90; PBRT §13.7 / §14.5.4 (PBRT form differs — see "
                 "description).";
    return def;
}

FormulaDefinition PhysicsTemplates::createSrgbToLinear()
{
    // Exact IEC 61966-2-1 sRGB decode, per channel (R/G/B, never alpha).
    FormulaDefinition def;
    def.name = "srgb_to_linear";
    def.category = "color";
    def.description = "sRGB → linear decode (one channel, [0,1]). FULL: "
                      "c <= 0.04045 ? c/12.92 : pow((c+0.055)/1.055, 2.4). "
                      "APPROXIMATE: pow(c, 2.2). Predicate max(0, 0.04045-c) is "
                      "nonzero (true) for c < 0.04045; the equality point lands "
                      "on the high branch, matching the standard's > boundary.";
    def.inputs = {
        {"c", VT::FLOAT, "", 0.0f}   // one channel in [0,1]
    };
    def.output = {VT::FLOAT, ""};

    // (c <= 0.04045) ? c/12.92 : pow((c+0.055)/1.055, 2.4)
    def.expressions[QT::FULL] =
        E::conditional(
            binOp("max", lit(0.0f), binOp("-", lit(0.04045f), var("c"))),
            binOp("/", var("c"), lit(12.92f)),
            binOp("pow",
                binOp("/", binOp("+", var("c"), lit(0.055f)), lit(1.055f)),
                lit(2.4f)));

    // Cheap gamma-2.2 (no linear toe near black).
    def.expressions[QT::APPROXIMATE] =
        binOp("pow", var("c"), lit(2.2f));

    def.source = "IEC 61966-2-1:1999; W3C CSS Color 4 reference code. Rounded "
                 "breakpoint 0.04045 (= 12.92·0.0031308). Not perfectly C1 / not "
                 "an exact inverse of the encode — use rounded IEC constants.";
    return def;
}

FormulaDefinition PhysicsTemplates::createLinearToSrgb()
{
    // Exact IEC 61966-2-1 sRGB encode, per channel (R/G/B, never alpha).
    FormulaDefinition def;
    def.name = "linear_to_srgb";
    def.category = "color";
    def.description = "linear → sRGB encode (one channel, [0,1]). FULL: "
                      "c <= 0.0031308 ? 12.92*c : 1.055*pow(c, 1/2.4) - 0.055. "
                      "APPROXIMATE: pow(c, 1/2.2). Predicate max(0, 0.0031308-c) "
                      "is nonzero (true) for c < 0.0031308.";
    def.inputs = {
        {"c", VT::FLOAT, "", 0.0f}   // one channel in [0,1]
    };
    def.output = {VT::FLOAT, ""};

    // (c <= 0.0031308) ? 12.92*c : 1.055*pow(c, 1/2.4) - 0.055
    def.expressions[QT::FULL] =
        E::conditional(
            binOp("max", lit(0.0f), binOp("-", lit(0.0031308f), var("c"))),
            binOp("*", lit(12.92f), var("c")),
            binOp("-",
                binOp("*", lit(1.055f),
                    binOp("pow", var("c"), lit(0.41666667f))),   // 1/2.4
                lit(0.055f)));

    // Cheap inverse gamma-2.2.
    def.expressions[QT::APPROXIMATE] =
        binOp("pow", var("c"), lit(0.45454545f));   // 1/2.2

    def.source = "IEC 61966-2-1:1999; exponent 1/2.4 = 0.41666….";
    return def;
}

} // namespace Vestige
