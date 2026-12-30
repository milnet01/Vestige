// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_setup_msi.cpp
/// @brief What the .msi's own actions say and decide (3D_E-S0803, spec §4.4).
#include "update/setup_messages.h"
#include "update/setup_msi.h"

#include <gtest/gtest.h>

using namespace Vestige::Update;

namespace
{

const std::wstring OUTER = L"C:\\Vestige\\";

bool has(const std::wstring& text, const std::wstring& part)
{
    return text.find(part) != std::wstring::npos;
}

}  // namespace

TEST(SetupMsiTest, OnlyTheFirstStepSaysThatNothingWasChanged)
{
    EXPECT_TRUE(has(helperTroubleMessage(HelperTrouble::NotStarted, true, OUTER),
                    L"Nothing was changed"));
    for (const auto& [trouble, isFirst] : {std::pair{HelperTrouble::NotStarted, false},
                                          std::pair{HelperTrouble::StoppedEarly, false},
                                          std::pair{HelperTrouble::StoppedEarly, true}})
    {
        const std::wstring text = helperTroubleMessage(trouble, isFirst, OUTER);
        EXPECT_FALSE(has(text, L"Nothing was changed"));
        EXPECT_TRUE(has(text, OUTER));
        EXPECT_TRUE(has(text, L"Run the setup again"));
        EXPECT_LE(text.size(), LONGEST_SETUP_MESSAGE + OUTER.size());
    }
}

TEST(SetupMsiTest, TheVolumeOfAFolderIsItsDriveOrShare)
{
    EXPECT_EQ(volumeOf(L"C:\\Vestige\\app"), L"C:\\");
    EXPECT_EQ(volumeOf(L"C:"), L"C:\\");
    for (const wchar_t* folder : {L"\\\\server\\share", L"\\\\server\\share\\",
                                  L"\\\\server\\share\\a\\Vestige\\"})
    {
        EXPECT_EQ(volumeOf(folder), L"\\\\server\\share\\");
    }
    for (const wchar_t* folder : {L"", L"Vestige", L"\\Vestige", L"\\\\", L"\\\\server",
                                  L"\\\\server\\"})
    {
        EXPECT_EQ(volumeOf(folder), L"");
    }
}
