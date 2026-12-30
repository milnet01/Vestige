// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file people_test_helpers.h
/// @brief The shipped people.json and small libraries of people, for tests of minds.
#pragma once

#include "mind/people_library.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string>

namespace Vestige::Test
{

inline std::string shippedPeopleFile()
{
    return std::string(VESTIGE_SOURCE_ROOT) + "/assets/people.json";
}

inline PeopleLibrary shippedPeople()
{
    PeopleLibrary people;
    EXPECT_TRUE(people.loadFromFile(shippedPeopleFile()));
    return people;
}

inline PeopleLibrary peopleFrom(const char* text)
{
    PeopleLibrary people;
    EXPECT_TRUE(people.loadFromJson(nlohmann::json::parse(text)));
    return people;
}

} // namespace Vestige::Test
