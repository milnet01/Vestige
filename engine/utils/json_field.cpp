// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file json_field.cpp
/// @brief The warnings of the JSON field readers.
#include "utils/json_field.h"

#include "core/logger.h"

#include <utility>

namespace Vestige::JsonField
{

namespace
{

/// The innermost Scope of this thread; null outside a load.
thread_local Scope* t_scope = nullptr;

} // namespace

Scope::Scope(std::string what)
    : m_what(std::move(what))
    , m_outer(t_scope)
{
    t_scope = this;
}

Scope::~Scope()
{
    if (m_outer)
    {
        m_outer->m_warnings += m_warnings;
    }
    t_scope = m_outer;
}

void warn(const std::string& problem)
{
    if (t_scope)
    {
        ++t_scope->m_warnings;
        Logger::warning("Load: " + t_scope->m_what + ": " + problem);
        return;
    }
    Logger::warning("Load: " + problem);
}

void warnUnusable(const char* key)
{
    warn(std::string("\"") + key + "\" has a value that cannot be used; its default is kept");
}

void warnLimited(const char* key)
{
    warn(std::string("\"") + key + "\" is outside its limits; the nearest one is used");
}

void checkName(const char* key, const std::string& name, const std::string& used)
{
    if (name != used)
    {
        warn(std::string("\"") + key + "\" holds the unknown name '" + name + "'; '" + used
             + "' is used");
    }
}

const nlohmann::json& arrayAt(const nlohmann::json& obj, const char* key)
{
    static const nlohmann::json EMPTY = nlohmann::json::array();
    const auto it = obj.find(key);
    if (it == obj.end())
    {
        return EMPTY;
    }
    if (!it->is_array())
    {
        warnUnusable(key);
        return EMPTY;
    }
    return *it;
}

} // namespace Vestige::JsonField
