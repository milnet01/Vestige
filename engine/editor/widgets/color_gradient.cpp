// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file color_gradient.cpp
/// @brief ColorGradient implementation.
#include "editor/widgets/color_gradient.h"
#include "utils/json_number.h"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace Vestige
{

glm::vec4 ColorGradient::evaluate(float t) const
{
    if (stops.empty())
    {
        return glm::vec4(1.0f);
    }

    if (stops.size() == 1 || t <= stops.front().position)
    {
        return stops.front().color;
    }

    if (t >= stops.back().position)
    {
        return stops.back().color;
    }

    // Find the two stops that bracket t
    for (size_t i = 0; i + 1 < stops.size(); ++i)
    {
        const auto& a = stops[i];
        const auto& b = stops[i + 1];

        if (t >= a.position && t <= b.position)
        {
            float range = b.position - a.position;
            if (range < 0.0001f)
            {
                return a.color;
            }
            float factor = (t - a.position) / range;
            return glm::mix(a.color, b.color, factor);
        }
    }

    return stops.back().color;
}

void ColorGradient::addStop(float position, const glm::vec4& color)
{
    stops.push_back({position, color});
    sort();
}

void ColorGradient::removeStop(int index)
{
    if (index < 0 || index >= static_cast<int>(stops.size()))
    {
        return;
    }
    if (stops.size() <= 2)
    {
        return;
    }
    stops.erase(stops.begin() + index);
}

void ColorGradient::sort()
{
    std::sort(stops.begin(), stops.end(),
              [](const ColorStop& a, const ColorStop& b)
              {
                  return a.position < b.position;
              });
}

int ColorGradient::sortTracking(int index)
{
    if (index < 0 || index >= static_cast<int>(stops.size()))
    {
        sort();
        return -1;
    }

    // Sort an index permutation so the tracked stop can be found afterwards;
    // equal positions keep their order, so the stop is never confused with a twin.
    std::vector<int> order(stops.size());
    for (size_t i = 0; i < order.size(); ++i)
    {
        order[i] = static_cast<int>(i);
    }
    std::stable_sort(order.begin(), order.end(),
                     [this](int a, int b)
                     {
                         return stops[static_cast<size_t>(a)].position
                              < stops[static_cast<size_t>(b)].position;
                     });

    std::vector<ColorStop> sorted;
    sorted.reserve(stops.size());
    int newIndex = -1;
    for (size_t i = 0; i < order.size(); ++i)
    {
        sorted.push_back(stops[static_cast<size_t>(order[i])]);
        if (order[i] == index)
        {
            newIndex = static_cast<int>(i);
        }
    }
    stops = std::move(sorted);
    return newIndex;
}

int ColorGradient::indexAfterRemoval(int index, int removed)
{
    if (index == removed)
    {
        return -1;
    }
    return (index > removed) ? index - 1 : index;
}

nlohmann::json ColorGradient::toJson() const
{
    nlohmann::json j = nlohmann::json::array();
    for (const auto& stop : stops)
    {
        j.push_back({
            {"pos", stop.position},
            {"r", stop.color.r},
            {"g", stop.color.g},
            {"b", stop.color.b},
            {"a", stop.color.a}
        });
    }
    return j;
}

ColorGradient ColorGradient::fromJson(const nlohmann::json& j)
{
    ColorGradient grad;
    grad.stops.clear();

    // A scene file supplies this array, so its length must not decide how much
    // is allocated. Same cap as AnimationCurve::fromJson.
    constexpr size_t MAX_STOPS = 65536;

    if (j.is_array())
    {
        for (const auto& item : j)
        {
            if (grad.stops.size() >= MAX_STOPS)
            {
                break;
            }
            if (!item.is_object())
            {
                continue;
            }
            ColorStop stop;
            stop.position = JsonNumber::valueOr(item, "pos", 0.0f);
            stop.color.r = JsonNumber::valueOr(item, "r", 1.0f);
            stop.color.g = JsonNumber::valueOr(item, "g", 1.0f);
            stop.color.b = JsonNumber::valueOr(item, "b", 1.0f);
            stop.color.a = JsonNumber::valueOr(item, "a", 1.0f);
            grad.stops.push_back(stop);
        }
    }

    if (grad.stops.size() < 2)
    {
        grad.stops = {
            {0.0f, {1.0f, 1.0f, 1.0f, 1.0f}},
            {1.0f, {1.0f, 1.0f, 1.0f, 0.0f}}
        };
    }

    grad.sort();
    return grad;
}

} // namespace Vestige
