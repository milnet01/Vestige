// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file humanoid_rig.cpp
/// @brief Humanoid skeleton recognition implementation.
#include "animation/humanoid_rig.h"
#include "animation/skeleton.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

enum class Side
{
    NONE,
    LEFT,
    RIGHT
};

enum class Kind
{
    OTHER,
    TORSO,
    HEAD,
    ARM,
    LEG
};

/// What a joint's name says it is.
struct NamedJoint
{
    int joint = -1;
    int depth = 0;
    Kind kind = Kind::OTHER;
    Side side = Side::NONE;
    bool isShoulder = false;  ///< Often the collarbone, which has no part of its own.
    bool isLowerLimb = false;  ///< A forearm or shin.
    bool isLimbEnd = false;    ///< A hand or foot.
    bool isNeck = false;
};

/// The words of splitJointName(), without their places.
std::vector<std::string> wordsOf(const std::string& name)
{
    std::vector<std::string> texts;
    for (JointNameWord& word : splitJointName(name))
    {
        texts.push_back(std::move(word.text));
    }
    return texts;
}

bool hasAny(const std::vector<std::string>& words, std::initializer_list<const char*> wanted)
{
    return std::any_of(wanted.begin(), wanted.end(), [&words](const char* word)
    {
        return std::find(words.begin(), words.end(), word) != words.end();
    });
}

NamedJoint readName(const std::string& name)
{
    NamedJoint result;
    const std::vector<std::string> words = wordsOf(name);
    // Helper bones, fingers, toes and face bones are parts of a part.
    if (hasAny(words, {"twist", "roll", "end", "ik", "pole", "target", "ctrl", "helper", "toe",
                       "toes", "ball", "finger", "fingers", "thumb", "index", "middle", "ring",
                       "pinky", "little", "clavicle", "collar", "eye", "jaw", "tail"}))
    {
        return result;
    }
    const std::vector<JointNameWord> placedWords = splitJointName(name);
    if (const JointNameWord* side = findSideWord(placedWords))
    {
        result.side = side->text.front() == 'l' ? Side::LEFT : Side::RIGHT;
    }

    if (result.side != Side::NONE)
    {
        result.isLowerLimb = hasAny(words, {"fore", "lower", "forearm", "lowerarm", "elbow",
                                            "lowerleg", "calf", "shin", "knee"});
        result.isLimbEnd = hasAny(words, {"hand", "wrist", "foot", "ankle"});
        // DAZ calls the upper arm "shldr" and the collarbone "collar".
        if (hasAny(words, {"arm", "upperarm", "lowerarm", "forearm", "elbow", "hand", "wrist",
                           "shldr"}))
        {
            result.kind = Kind::ARM;
        }
        else if (hasAny(words, {"shoulder"}))
        {
            result.kind = Kind::ARM;
            result.isShoulder = true;
        }
        else if (hasAny(words, {"leg", "upleg", "upperleg", "lowerleg", "thigh", "calf", "shin",
                                "knee", "foot", "ankle", "hip"}))
        {
            result.kind = Kind::LEG;
        }
    }
    else if (hasAny(words, {"head", "neck"}))
    {
        result.kind = Kind::HEAD;
        result.isNeck = !hasAny(words, {"head"});
    }
    else if (hasAny(words, {"hips", "hip", "pelvis", "spine", "chest", "torso", "abdomen",
                            "waist"}))
    {
        result.kind = Kind::TORSO;
    }
    return result;
}

/// True when two joint names differ only in their numbers: "thigh.L" and
/// "thigh.L.001".
bool sameButForNumbers(const std::string& a, const std::string& b)
{
    const auto lettersOf = [](const std::string& name)
    {
        std::vector<std::string> words = wordsOf(name);
        words.erase(std::remove_if(words.begin(), words.end(), [](const std::string& word)
        {
            return std::isdigit(static_cast<unsigned char>(word.front())) != 0;
        }), words.end());
        return words;
    };
    return lettersOf(a) == lettersOf(b);
}

/// The joints of one limb, from the body outwards, one for each of its bones.
/// Empty when it starts below the elbow or knee.
std::vector<int> limbChain(const Skeleton& skeleton, const std::vector<NamedJoint>& byDepth,
                           Kind kind, Side side)
{
    // "Shoulder, Arm, ForeArm" starts at Arm, but "Shoulder, Elbow, Wrist" has
    // no other name for the upper arm.
    const auto nameOf = [&skeleton](int joint) -> const std::string&
    {
        return skeleton.m_joints[static_cast<std::size_t>(joint)].name;
    };
    const bool shoulderIsCollarbone =
        std::any_of(byDepth.begin(), byDepth.end(), [&](const NamedJoint& named)
    {
        return named.side == side && !named.isShoulder && !named.isLowerLimb
            && hasAny(wordsOf(nameOf(named.joint)), {"arm", "upperarm"});
    });
    // "thigh, thigh.001, shin, shin.001" has two joints on each bone, but in
    // "leg, leg.001, foot" the second is the shin: nothing else is named so.
    const bool numbersAreSegments =
        std::any_of(byDepth.begin(), byDepth.end(), [&](const NamedJoint& named)
    {
        return named.kind == kind && named.side == side && named.isLowerLimb;
    });
    std::vector<int> chain;
    for (const NamedJoint& named : byDepth)
    {
        if (named.kind != kind || named.side != side
            || (named.isShoulder && shoulderIsCollarbone))
        {
            continue;
        }
        if (chain.empty())
        {
            if (named.isLowerLimb || named.isLimbEnd)
            {
                return chain;
            }
            chain.push_back(named.joint);
        }
        else if (isJointInBranch(skeleton, named.joint, chain.back())
                 && !(numbersAreSegments
                      && sameButForNumbers(nameOf(named.joint), nameOf(chain.back()))))
        {
            chain.push_back(named.joint);
        }
    }
    return chain;
}

glm::vec3 positionOf(const std::vector<glm::mat4>& transforms, int joint)
{
    return glm::vec3(transforms[static_cast<std::size_t>(joint)][3]);
}

/// Where a bone ends when no joint marks it (a forearm with no hand joint).
/// Its own axis that matches the one its parent's bone runs along shows the way.
glm::vec3 endOfLastBone(const std::vector<glm::mat4>& transforms, int parent, int joint)
{
    const glm::vec3 start = positionOf(transforms, joint);
    const glm::vec3 parentBone = start - positionOf(transforms, parent);
    const glm::quat parentTurn = jointRotation(transforms[static_cast<std::size_t>(parent)]);
    const glm::quat turn = jointRotation(transforms[static_cast<std::size_t>(joint)]);
    const glm::vec3 bone = turn * (glm::inverse(parentTurn) * parentBone);
    // Rigs whose joints share no axis convention: carry straight on.
    return start + (glm::dot(bone, parentBone) > 0.0f ? bone : parentBone);
}

/// The joint that shows where a foot points: its toes, else the first joint
/// that hangs from it and is not its heel. -1 when it has none.
int toeOf(const Skeleton& skeleton, int foot)
{
    int other = -1;
    for (std::size_t i = 0; i < skeleton.m_joints.size(); ++i)
    {
        const auto joint = static_cast<int>(i);
        if (joint == foot || !isJointInBranch(skeleton, joint, foot))
        {
            continue;
        }
        const std::vector<std::string> words = wordsOf(skeleton.m_joints[i].name);
        if (hasAny(words, {"toe", "toes", "ball"}))
        {
            return joint;
        }
        if (other < 0 && skeleton.m_joints[i].parentIndex == foot && !hasAny(words, {"heel"}))
        {
            other = joint;
        }
    }
    return other;
}

} // namespace

std::vector<JointNameWord> splitJointName(const std::string& name)
{
    std::vector<JointNameWord> words;
    char previous = '\0';
    for (std::size_t i = 0; i < name.size(); ++i)
    {
        const char c = name[i];
        const auto code = static_cast<unsigned char>(c);
        if (std::isalnum(code) == 0)
        {
            previous = '\0';
            continue;
        }
        const auto before = static_cast<unsigned char>(previous);
        const bool startsWord = previous == '\0'
            || (std::isupper(code) != 0 && std::islower(before) != 0)
            || ((std::isdigit(code) != 0) != (std::isdigit(before) != 0));
        if (startsWord)
        {
            words.push_back({"", i});
        }
        words.back().text.push_back(static_cast<char>(std::tolower(code)));
        previous = c;
    }
    return words;
}

const JointNameWord* findSideWord(const std::vector<JointNameWord>& words)
{
    const auto find = [&words](const char* letter, const char* whole) -> const JointNameWord*
    {
        const auto found = std::find_if(words.begin(), words.end(), [&](const JointNameWord& word)
        {
            return word.text == letter || word.text == whole;
        });
        return found != words.end() ? &*found : nullptr;
    };
    const JointNameWord* left = find("l", "left");
    return left ? left : find("r", "right");
}

int jointDepth(const Skeleton& skeleton, int joint)
{
    const int count = skeleton.getJointCount();
    int depth = 0;
    int parent = skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
    // A parent cycle in a malformed skeleton ends after count steps.
    while (parent >= 0 && parent < count && depth < count)
    {
        ++depth;
        parent = skeleton.m_joints[static_cast<std::size_t>(parent)].parentIndex;
    }
    return depth;
}

bool isJointInBranch(const Skeleton& skeleton, int joint, int ancestor)
{
    const int count = skeleton.getJointCount();
    for (int step = 0; joint >= 0 && joint < count && step <= count; ++step)
    {
        if (joint == ancestor)
        {
            return true;
        }
        joint = skeleton.m_joints[static_cast<std::size_t>(joint)].parentIndex;
    }
    return false;
}

bool findHumanoidRig(const Skeleton& skeleton, const std::vector<glm::mat4>& jointTransforms,
                     HumanoidRig& outRig)
{
    HumanoidRig rig;
    rig.joints.fill(-1);
    const int count = skeleton.getJointCount();
    if (jointTransforms.size() != static_cast<std::size_t>(count))
    {
        return false;
    }

    std::vector<NamedJoint> named;
    for (int i = 0; i < count; ++i)
    {
        NamedJoint joint = readName(skeleton.m_joints[static_cast<std::size_t>(i)].name);
        joint.joint = i;
        joint.depth = jointDepth(skeleton, i);
        named.push_back(joint);
    }
    std::stable_sort(named.begin(), named.end(),
                     [](const NamedJoint& a, const NamedJoint& b) { return a.depth < b.depth; });

    const auto set = [&rig](HumanoidPart part, int joint)
    {
        rig.joints[static_cast<std::size_t>(part)] = joint;
    };
    const auto setLimb = [&](Kind kind, Side side, HumanoidPart upper)
    {
        const std::vector<int> chain = limbChain(skeleton, named, kind, side);
        const auto first = static_cast<std::size_t>(upper);
        for (std::size_t i = 0; i < 3 && i < chain.size(); ++i)
        {
            rig.joints[first + i] = chain[i];
        }
        return chain.size() >= 2;
    };
    if (!setLimb(Kind::ARM, Side::LEFT, HumanoidPart::LEFT_UPPER_ARM)
        || !setLimb(Kind::ARM, Side::RIGHT, HumanoidPart::RIGHT_UPPER_ARM)
        || !setLimb(Kind::LEG, Side::LEFT, HumanoidPart::LEFT_UPPER_LEG)
        || !setLimb(Kind::LEG, Side::RIGHT, HumanoidPart::RIGHT_UPPER_LEG))
    {
        return false;
    }
    const int leftArm = rig.joint(HumanoidPart::LEFT_UPPER_ARM);
    const int rightArm = rig.joint(HumanoidPart::RIGHT_UPPER_ARM);
    const int leftLeg = rig.joint(HumanoidPart::LEFT_UPPER_LEG);
    const int rightLeg = rig.joint(HumanoidPart::RIGHT_UPPER_LEG);

    // Up the back: the hips carry the legs, the last torso joint both arms.
    std::vector<int> back;
    for (const NamedJoint& joint : named)
    {
        if (joint.kind == Kind::TORSO && isJointInBranch(skeleton, leftArm, joint.joint)
            && isJointInBranch(skeleton, rightArm, joint.joint))
        {
            back.push_back(joint.joint);
        }
        // The shallowest head; else the last neck joint below the hips.
        const int head = rig.joint(HumanoidPart::HEAD);
        if (joint.kind == Kind::HEAD
            && (head < 0
                || readName(skeleton.m_joints[static_cast<std::size_t>(head)].name).isNeck))
        {
            set(HumanoidPart::HEAD, joint.joint);
        }
    }
    if (back.empty() || !isJointInBranch(skeleton, leftLeg, back.front())
        || !isJointInBranch(skeleton, rightLeg, back.front()))
    {
        return false;
    }
    set(HumanoidPart::HIPS, back.front());
    if (back.size() >= 2)
    {
        set(HumanoidPart::CHEST, back.back());
    }
    if (back.size() >= 3)
    {
        set(HumanoidPart::SPINE, back[1]);
    }

    const auto at = [&jointTransforms](int joint) { return positionOf(jointTransforms, joint); };
    const glm::vec3 shoulders = (at(leftArm) + at(rightArm)) * 0.5f;
    const glm::vec3 hips = (at(leftLeg) + at(rightLeg)) * 0.5f;
    const glm::vec3 trunk = shoulders - hips;
    // A four-legged animal can have the same joint names, but its legs hang
    // across its trunk.
    const glm::vec3 legs = (at(rig.joint(HumanoidPart::LEFT_LOWER_LEG))
                            + at(rig.joint(HumanoidPart::RIGHT_LOWER_LEG))) * 0.5f - hips;
    if (glm::dot(legs, trunk) > -0.5f * glm::length(legs) * glm::length(trunk))
    {
        return false;
    }
    const glm::vec3 front = glm::cross(at(leftLeg) - at(rightLeg), trunk);
    // Also false for a NaN.
    if (!(glm::length(trunk) > 1e-6f)
        || !(glm::length(front) > 1e-3f * glm::dot(trunk, trunk)))
    {
        return false;
    }
    rig.up = glm::normalize(trunk);
    rig.front = glm::normalize(front);
    // Drawn mirrored (a scale of -1), its left leg is on the right.
    const int hipsJoint = rig.joint(HumanoidPart::HIPS);
    if (glm::determinant(glm::mat3(jointTransforms[static_cast<std::size_t>(hipsJoint)])) < 0.0f)
    {
        rig.front = -rig.front;
    }

    // Toes point forward even in a file that has left and right swapped.
    const int feet[] = {rig.joint(HumanoidPart::LEFT_FOOT), rig.joint(HumanoidPart::RIGHT_FOOT)};
    float toesForward = 0.0f;
    for (const int foot : feet)
    {
        const int toe = foot >= 0 ? toeOf(skeleton, foot) : -1;
        toesForward += toe >= 0 ? glm::dot(at(toe) - at(foot), rig.front) : 0.0f;
    }
    if (toesForward < 0.0f)
    {
        rig.front = -rig.front;
    }

    const int head = rig.joint(HumanoidPart::HEAD);
    const glm::vec3 top = head >= 0 ? at(head) : shoulders;
    for (std::size_t part = 0; part < HUMANOID_PART_COUNT; ++part)
    {
        if (rig.joints[part] >= 0)
        {
            rig.height = std::max(rig.height, glm::dot(top - at(rig.joints[part]), rig.up));
        }
    }

    // The far end of each bone.
    const auto setEnd = [&rig](HumanoidPart part, const glm::vec3& end)
    {
        rig.boneEnds[static_cast<std::size_t>(part)] = end;
    };
    const int spine = rig.joint(HumanoidPart::SPINE);
    const int chest = rig.joint(HumanoidPart::CHEST);
    setEnd(HumanoidPart::HIPS, spine >= 0 ? at(spine) : (chest >= 0 ? at(chest) : top));
    setEnd(HumanoidPart::SPINE, chest >= 0 ? at(chest) : top);
    setEnd(HumanoidPart::CHEST, top);
    setEnd(HumanoidPart::HEAD, top + rig.up * (0.12f * rig.height));
    for (const HumanoidPart upper : {HumanoidPart::LEFT_UPPER_ARM, HumanoidPart::RIGHT_UPPER_ARM,
                                     HumanoidPart::LEFT_UPPER_LEG, HumanoidPart::RIGHT_UPPER_LEG})
    {
        const auto first = static_cast<std::size_t>(upper);
        const int upperJoint = rig.joints[first];
        const int lowerJoint = rig.joints[first + 1];
        const int endJoint = rig.joints[first + 2];
        const glm::vec3 lowerEnd = endJoint >= 0
            ? at(endJoint) : endOfLastBone(jointTransforms, upperJoint, lowerJoint);
        rig.boneEnds[first] = at(lowerJoint);
        rig.boneEnds[first + 1] = lowerEnd;
        const bool isLeg = upper == HumanoidPart::LEFT_UPPER_LEG
            || upper == HumanoidPart::RIGHT_UPPER_LEG;
        const glm::vec3 lowerBone = lowerEnd - at(lowerJoint);
        rig.boneEnds[first + 2] = lowerEnd + (isLeg
            ? rig.front * (0.11f * rig.height)
            : lowerBone * (0.11f * rig.height / std::max(glm::length(lowerBone), 1e-6f)));
    }
    outRig = rig;
    return true;
}

} // namespace Vestige
