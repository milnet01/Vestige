// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_load_guard.cpp
/// @brief A loader that throws refuses its file (3D_E-1601).
#include "utils/load_guard.h"

#include <gtest/gtest.h>

#include <memory>
#include <new>
#include <stdexcept>

namespace Vestige::Test
{

TEST(LoadGuard, WhatALoaderThrowsRefusesTheFile)
{
    EXPECT_FALSE(loadOrRefuse("Model", "a.obj",
                              []() -> bool { throw std::out_of_range("damaged"); }));
    EXPECT_EQ(loadOrRefuse("Model", "a.glb",
                           []() -> std::unique_ptr<int> { throw std::bad_alloc(); }), nullptr);
    const LogEntry last = Logger::getEntries().back();
    EXPECT_EQ(last.level, LogLevel::Error);
    EXPECT_NE(last.message.find("a.glb"), std::string::npos) << last.message;
}

TEST(LoadGuard, AResultPassesThrough)
{
    EXPECT_EQ(*loadOrRefuse("Model", "a.glb", [] { return std::make_unique<int>(7); }), 7);
}

} // namespace Vestige::Test
