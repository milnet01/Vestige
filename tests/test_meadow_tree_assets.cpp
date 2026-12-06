// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

// 3D_E-1045: a build from the public source must have every meadow tree model.
// The check reads git's own file list (tracked, or untracked-but-not-ignored, so
// a model that would be committed counts) instead of the disk, because the
// maintainer's git-ignored nature_local/ folder hides a missing model.

#include <gtest/gtest.h>

#include "environment/meadow_terrain.h"

#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

#ifndef _WIN32
std::set<std::string> publicFiles()
{
    std::set<std::string> files;
    const std::string cmd = std::string("git -C \"") + VESTIGE_SOURCE_ROOT
        + "\" ls-files --cached --others --exclude-standard -- assets/models/nature 2>/dev/null";
    FILE* pipe = popen(cmd.c_str(), "r");
    if (pipe == nullptr)
    {
        return files;
    }
    char buf[4096];
    while (fgets(buf, sizeof(buf), pipe) != nullptr)
    {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
        {
            line.pop_back();
        }
        files.insert(line);
    }
    pclose(pipe);
    return files;
}

// Every non-data "uri" a glTF names, relative to the glTF's folder.
std::vector<std::string> gltfUris(const std::string& path)
{
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    std::vector<std::string> uris;
    size_t pos = 0;
    while ((pos = text.find("\"uri\"", pos)) != std::string::npos)
    {
        const size_t open = text.find('"', text.find(':', pos) + 1);
        const size_t close = text.find('"', open + 1);
        const std::string uri = text.substr(open + 1, close - open - 1);
        if (uri.rfind("data:", 0) != 0)
        {
            uris.push_back(uri);
        }
        pos = close;
    }
    return uris;
}
#endif

}  // namespace

TEST(MeadowTreeAssets, EverySpeciesModelIsInThePublicSource)
{
#ifdef _WIN32
    GTEST_SKIP() << "git file list read is POSIX only";
#else
    const std::set<std::string> files = publicFiles();
    if (files.empty())
    {
        GTEST_SKIP() << "not a git checkout";
    }
    std::vector<MeadowTreeSpecies> all = meadowFieldTreeSpecies();
    all.insert(all.end(), meadowHeroTreeSpecies().begin(), meadowHeroTreeSpecies().end());
    for (const MeadowTreeSpecies& s : all)
    {
        const std::string dir = std::string("assets/models/nature/gameready/") + s.folder + "/";
        const std::string lod0 = dir + s.stem + "_lod0.gltf";
        ASSERT_TRUE(files.count(lod0)) << "not in the public source: " << lod0;
        for (const std::string& uri : gltfUris(std::string(VESTIGE_SOURCE_ROOT) + "/" + lod0))
        {
            EXPECT_TRUE(files.count(dir + uri))
                << lod0 << " needs " << uri << ", not in the public source";
        }
    }
#endif
}

TEST(MeadowTreeAssets, OneMissingSpeciesDropsOnlyThatSpecies)
{
    const std::vector<MeadowTreeSpecies>& field = meadowFieldTreeSpecies();
    const std::vector<MeadowTreeSpecies> kept = keepAvailableTreeSpecies(
        field, [](const MeadowTreeSpecies& s) { return std::string(s.folder) != "birch"; });
    EXPECT_EQ(kept.size() + 1, field.size());
    for (const MeadowTreeSpecies& s : kept)
    {
        EXPECT_STRNE(s.folder, "birch");
    }
}
