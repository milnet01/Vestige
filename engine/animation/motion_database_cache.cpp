// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database_cache.cpp
/// @brief MotionDatabaseCache implementation.
#include "animation/motion_database_cache.h"

#include "animation/humanoid_rig.h"
#include "animation/mirror_generator.h"
#include "animation/skeleton_animator.h"
#include "core/job_system.h"
#include "core/logger.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace Vestige
{

bool isMatchableClip(const AnimationClip& clip, const std::vector<std::string>& excludedClips)
{
    const bool movesAJoint =
        std::any_of(clip.m_channels.begin(), clip.m_channels.end(),
                    [](const AnimationChannel& channel) { return channel.jointIndex >= 0; });
    return movesAJoint && clip.getDuration() > 0.0f
        && std::find(excludedClips.begin(), excludedClips.end(), clip.getName())
               == excludedClips.end();
}

bool SharedMotionDatabase::isFor(const SkeletonAnimator& animator,
                                 const std::vector<std::string>& excludedClips) const
{
    const auto& all = animator.getClips();
    if (skeleton != animator.getSkeleton() || clips.size() != all.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        const bool wanted = isMatchableClip(*all[i], excludedClips);
        if (clips[i] != (wanted ? all[i] : nullptr))
        {
            return false;
        }
    }
    return true;
}

void SharedMotionDatabase::finish(const std::function<std::shared_ptr<MotionDatabase>()>& build)
{
    std::shared_ptr<MotionDatabase> made;
    try
    {
        made = build();
    }
    catch (const std::exception& error)
    {
        Logger::error(std::string("Motion matching: building a motion database failed: ")
                      + error.what());
    }
    const bool usable = made && made->isBuilt();
    if (usable)
    {
        database = std::move(made);
    }
    state.store(usable ? State::READY : State::FAILED, std::memory_order_release);
}

std::shared_ptr<SharedMotionDatabase> MotionDatabaseCache::get(
    const SkeletonAnimator& animator, const HumanoidRig& rig,
    const std::vector<std::string>& excludedClips, JobSystem& jobs)
{
    m_databases.erase(std::remove_if(m_databases.begin(), m_databases.end(),
                                     [](const auto& database) { return database.expired(); }),
                      m_databases.end());
    for (const auto& held : m_databases)
    {
        auto database = held.lock();
        if (database && database->isFor(animator, excludedClips))
        {
            return database;
        }
    }

    auto shared = std::make_shared<SharedMotionDatabase>();
    shared->skeleton = animator.getSkeleton();
    for (const auto& clip : animator.getClips())
    {
        shared->clips.push_back(isMatchableClip(*clip, excludedClips) ? clip : nullptr);
    }
    m_databases.push_back(shared);

    // A model has few clips, most of them loops, and none that goes from one to
    // another. Counted evenly, the feet of a character that stands are nearer to
    // any standing pose than to a walk, and it would glide.
    // TODO: revisit via Formula Workbench
    constexpr float TRAJECTORY_WEIGHT = 8.0f;
    const FeatureSchema schema = FeatureSchema::createDefault(
        rig.joint(HumanoidPart::LEFT_FOOT), rig.joint(HumanoidPart::RIGHT_FOOT),
        rig.joint(HumanoidPart::HIPS), TRAJECTORY_WEIGHT);
    // The worker holds what it reads, so a character removed meanwhile is no harm.
    jobs.submitBackground([shared, schema]()
    {
        shared->finish([&]()
        {
            std::vector<AnimClipEntry> entries;
            entries.reserve(shared->clips.size());
            for (const auto& clip : shared->clips)
            {
                const bool loops = clip && MotionDatabase::isSeamlessLoop(*clip, *shared->skeleton);
                entries.push_back({clip, 0u, loops});
            }
            auto database = std::make_shared<MotionDatabase>();
            database->build(schema, entries, *shared->skeleton, 30.0f,
                            MirrorGenerator::autoDetect(*shared->skeleton).bonePairs);
            return database;
        });
    });
    return shared;
}

} // namespace Vestige
