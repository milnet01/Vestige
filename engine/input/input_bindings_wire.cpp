// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file input_bindings_wire.cpp
/// @brief Implementation of the binding-level JSON wire helpers.

#include "input/input_bindings_wire.h"
#include "utils/json_number.h"

#include <nlohmann/json.hpp>

namespace Vestige
{

using nlohmann::json;

json bindingToJson(const InputBindingWire& b)
{
    return json{
        {"device",   b.device},
        {"scancode", b.scancode},
    };
}

InputBindingWire bindingFromJson(const json& j)
{
    // A field of the wrong type keeps its default instead of throwing, so
    // one bad binding cannot abort the whole settings parse (3D_E-1139).
    InputBindingWire b;
    if (const auto it = j.find("device"); it != j.end() && it->is_string())
    {
        b.device = it->get<std::string>();
    }
    if (const auto it = j.find("scancode"); it != j.end())
    {
        int code = -1;
        if (JsonNumber::toInt(*it, code))
        {
            b.scancode = code;
        }
    }
    if (b.device == "none")
    {
        b.scancode = -1;
    }
    return b;
}

json actionBindingToJson(const ActionBindingWire& ab)
{
    return json{
        {"id",        ab.id},
        {"primary",   bindingToJson(ab.primary)},
        {"secondary", bindingToJson(ab.secondary)},
        {"gamepad",   bindingToJson(ab.gamepad)},
    };
}

ActionBindingWire actionBindingFromJson(const json& j)
{
    ActionBindingWire ab;
    if (j.contains("id") && j["id"].is_string())
    {
        ab.id = j["id"].get<std::string>();
    }
    if (j.contains("primary") && j["primary"].is_object())
    {
        ab.primary = bindingFromJson(j["primary"]);
    }
    if (j.contains("secondary") && j["secondary"].is_object())
    {
        ab.secondary = bindingFromJson(j["secondary"]);
    }
    if (j.contains("gamepad") && j["gamepad"].is_object())
    {
        ab.gamepad = bindingFromJson(j["gamepad"]);
    }
    return ab;
}

} // namespace Vestige
