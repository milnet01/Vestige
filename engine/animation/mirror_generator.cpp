// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mirror_generator.cpp
/// @brief Animation mirroring utilities implementation.

#include "animation/mirror_generator.h"
#include "animation/humanoid_rig.h"
#include "animation/skeleton_pose.h"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace Vestige
{

namespace
{

/// The word for the other side, in the same letter case: "L" gives "R".
std::string otherSide(const std::string& sideWord)
{
    const bool isLeft = std::tolower(static_cast<unsigned char>(sideWord.front())) == 'l';
    std::string other = sideWord.size() == 1 ? (isLeft ? "r" : "l") : (isLeft ? "right" : "left");
    for (std::size_t i = 0; i < other.size(); ++i)
    {
        // "Left" sets the first letter, "LEFT" all of them.
        const char model = sideWord[std::min<std::size_t>(i, 1) % sideWord.size()];
        if (std::isupper(static_cast<unsigned char>(model)) != 0)
        {
            other[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(other[i])));
        }
    }
    return other;
}

/// The name with its side swapped, or empty when it has none.
std::string swapSide(const std::string& name)
{
    const std::vector<JointNameWord> words = splitJointName(name);
    // A joint named just "L" is a letter, not a side.
    if (const JointNameWord* side = findSideWord(words); side && name.size() > 1)
    {
        std::string result = name;
        return result.replace(side->start, side->text.size(),
                              otherSide(name.substr(side->start, side->text.size())));
    }

    // A side run together with the next word: "leftfoot".
    for (const char* side : {"Left", "Right", "left", "right"})
    {
        const std::size_t place = name.find(side);
        if (place != std::string::npos)
        {
            std::string result = name;
            const std::string word = side;
            return result.replace(place, word.size(), otherSide(word));
        }
    }
    return "";
}

/// Finds the left-right pairs of one skeleton.
class PairFinder
{
public:
    explicit PairFinder(const Skeleton& skeleton)
        : m_skeleton(skeleton)
        , m_partners(skeleton.m_joints.size(), NONE)
    {
    }

    /// The arms and legs, part by part: files may number the two sides
    /// differently, so that arm_L_2 is an upper arm and arm_R_2 a lower one.
    void pairLimbs()
    {
        std::vector<glm::mat4> bind;
        bindPoseInModelSpace(m_skeleton, bind);
        HumanoidRig rig;
        if (!findHumanoidRig(m_skeleton, bind, rig))
        {
            return;
        }
        constexpr int PARTS_PER_LIMB = 3;
        for (const auto& [left, right] :
             {std::pair(HumanoidPart::LEFT_UPPER_ARM, HumanoidPart::RIGHT_UPPER_ARM),
              std::pair(HumanoidPart::LEFT_UPPER_LEG, HumanoidPart::RIGHT_UPPER_LEG)})
        {
            for (int i = 0; i < PARTS_PER_LIMB; ++i)
            {
                pair(rig.joints[static_cast<std::size_t>(left) + static_cast<std::size_t>(i)],
                     rig.joints[static_cast<std::size_t>(right) + static_cast<std::size_t>(i)]);
            }
        }
    }

    /// Every other joint whose name with the side swapped is a joint too.
    void pairNames()
    {
        const int count = m_skeleton.getJointCount();
        for (int joint = 0; joint < count; ++joint)
        {
            const std::string name =
                swapSide(m_skeleton.m_joints[static_cast<std::size_t>(joint)].name);
            const int other = name.empty() ? NONE : m_skeleton.findJoint(name);
            if (other >= 0 && hangAlike(joint, other))
            {
                pair(joint, other);
            }
        }
    }

    std::vector<std::pair<int, int>> takePairs() { return std::move(m_pairs); }

private:
    static constexpr int NONE = -1;

    int partnerOf(int joint) const { return m_partners[static_cast<std::size_t>(joint)]; }

    void pair(int left, int right)
    {
        if (left >= 0 && right >= 0 && left != right
            && partnerOf(left) == NONE && partnerOf(right) == NONE)
        {
            m_partners[static_cast<std::size_t>(left)] = right;
            m_partners[static_cast<std::size_t>(right)] = left;
            m_pairs.emplace_back(left, right);
        }
    }

    /// The nearest joint above that has a partner, or NONE.
    int pairedAbove(int joint) const
    {
        const int count = m_skeleton.getJointCount();
        // A parent cycle in a malformed skeleton ends after count steps.
        for (int step = 0; step < count; ++step)
        {
            joint = m_skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
            if (joint < 0 || joint >= count)
            {
                return NONE;
            }
            if (partnerOf(joint) != NONE)
            {
                return joint;
            }
        }
        return NONE;
    }

    /// False when the two hang from limbs that are not each other's mirror.
    bool hangAlike(int joint, int other) const
    {
        const int above = pairedAbove(joint);
        const int otherAbove = pairedAbove(other);
        return above == NONE ? otherAbove == NONE : partnerOf(above) == otherAbove;
    }

    const Skeleton& m_skeleton;
    std::vector<int> m_partners;
    std::vector<std::pair<int, int>> m_pairs;
};

} // namespace

std::string MirrorGenerator::mirroredName(const std::string& name)
{
    return swapSide(name);
}

MirrorConfig MirrorGenerator::autoDetect(const Skeleton& skeleton)
{
    PairFinder finder(skeleton);
    finder.pairLimbs();
    finder.pairNames();
    MirrorConfig config;
    config.bonePairs = finder.takePairs();
    return config;
}

MirrorConfig MirrorGenerator::fromNames(
    const Skeleton& skeleton,
    const std::vector<std::pair<std::string, std::string>>& namePairs)
{
    MirrorConfig config;

    for (const auto& pair : namePairs)
    {
        int left = skeleton.findJoint(pair.first);
        int right = skeleton.findJoint(pair.second);

        if (left >= 0 && right >= 0)
        {
            config.bonePairs.push_back({left, right});
        }
    }

    return config;
}

} // namespace Vestige
