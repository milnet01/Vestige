// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file color_vision_filter.cpp
/// @brief CVD matrix lookup tables (Machado, Oliveira & Fernandes 2009).
#include "renderer/color_vision_filter.h"

namespace Vestige
{

// GLM stores mat3 column-major: the nested initializer lists each
// describe a column, not a row. Values below are the severity-1.0
// protanomaly, deuteranomaly and tritanomaly matrices of Machado, Oliveira
// & Fernandes 2009, Table 1, as published on the authors' page
// (https://www.inf.ufrgs.br/~oliveira/pubs_files/CVD_Simulation/CVD_Simulation.html);
// severity 1.0 is the dichromat case. Rows in the paper are:
//     [ a b c ]
//     [ d e f ]
//     [ g h i ]
// which becomes glm::mat3({a,d,g},{b,e,h},{c,f,i}).

glm::mat3 colorVisionMatrix(ColorVisionMode mode)
{
    switch (mode)
    {
        case ColorVisionMode::Normal:
            return glm::mat3(1.0f);

        case ColorVisionMode::Protanopia:
            return glm::mat3(
                { 0.152286f,  0.114503f, -0.003882f},
                { 1.052583f,  0.786281f, -0.048116f},
                {-0.204868f,  0.099216f,  1.051998f});

        case ColorVisionMode::Deuteranopia:
            return glm::mat3(
                { 0.367322f,  0.280085f, -0.011820f},
                { 0.860646f,  0.672501f,  0.042940f},
                {-0.227968f,  0.047413f,  0.968881f});

        case ColorVisionMode::Tritanopia:
            return glm::mat3(
                { 1.255528f, -0.078411f,  0.004733f},
                {-0.076749f,  0.930809f,  0.691367f},
                {-0.178779f,  0.147602f,  0.303900f});
    }
    return glm::mat3(1.0f);
}

const char* colorVisionModeLabel(ColorVisionMode mode)
{
    switch (mode)
    {
        case ColorVisionMode::Normal:       return "Normal";
        case ColorVisionMode::Protanopia:   return "Protanopia";
        case ColorVisionMode::Deuteranopia: return "Deuteranopia";
        case ColorVisionMode::Tritanopia:   return "Tritanopia";
    }
    return "Normal";
}

} // namespace Vestige
