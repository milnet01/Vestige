// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matching_component.cpp
/// @brief MotionMatchingComponent implementation.
#include "animation/motion_matching_component.h"

#include "animation/skeleton_pose.h"
#include "scene/entity.h"
#include "scene/joint_space.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Vestige
{

std::atomic<int> MotionMatchingComponent::s_liveCount{0};

namespace
{

static_assert(MotionDatabase::MAX_ROOT_SPEED >= 4.0f * MotionMatchingComponent::MAX_SPEED,
              "a clip may be as fast as a character, with room to spare");

constexpr const char* NOT_UPRIGHT =
    "Will not walk: the skeleton does not stand upright facing +Z, both by itself and in the "
    "model. Turn it in the program it was made with, and apply the turn there.";

// How it moves. TODO: revisit via Formula Workbench
constexpr float CORNER_RADIUS = 0.15f;       ///< A point this near counts as passed (m).
constexpr float CORNER_SECONDS = 0.3f;       ///< And one it would reach within this time.
constexpr float LAST_RADIUS = 0.05f;         ///< It has arrived when it would go no further than this (m).
constexpr float STANDING_SPEED = 0.05f;      ///< Slower than this is standing (m/s).
constexpr float CARRIED_STANDING_SPEED = 0.15f;  ///< Carried slower than this it was nudged, and does not step (m/s).
constexpr float TRAVELLING_CLIP = 0.3f;      ///< A clip slower than this stays in place (m/s).
constexpr float SLOWEST_PLAYBACK = 0.6f;
constexpr float FASTEST_PLAYBACK = 1.6f;

glm::vec2 groundOf(const glm::vec3& v)
{
    return glm::vec2(v.x, v.z);
}

/// Whether a person with these directions stands on the ground, facing ahead.
bool isUpright(const glm::vec3& up, const glm::vec3& front)
{
    return up.y >= 0.9f && glm::dot(front, CHARACTER_FORWARD) >= 0.7f;
}

} // namespace

MotionMatchingComponent::MotionMatchingComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

MotionMatchingComponent::~MotionMatchingComponent()
{
    letGo();  // taken off a character that lives on
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

std::unique_ptr<Component> MotionMatchingComponent::clone() const
{
    auto copy = std::make_unique<MotionMatchingComponent>();
    copy->route = route;
    copy->loopRoute = loopRoute;
    copy->excludedClips = excludedClips;
    copy->setEnabled(isEnabled());
    return copy;
}

SkeletonAnimator* MotionMatchingComponent::findAnimator() const
{
    Entity* owner = getOwner();
    return owner ? owner->getComponent<SkeletonAnimator>() : nullptr;
}

void MotionMatchingComponent::walk(const glm::vec2& worldDirection, float speed)
{
    m_called = true;
    m_calledWish = Wish{};
    const float length = glm::length(worldDirection);
    if (std::isfinite(length) && length > 1.0e-4f && std::isfinite(speed) && speed > 0.0f)
    {
        m_calledWish = {worldDirection / length, std::min(speed, MAX_SPEED)};
    }
}

void MotionMatchingComponent::examineRig(const std::shared_ptr<Skeleton>& skeleton) const
{
    m_rigSkeleton = skeleton;
    m_rigProblem = nullptr;
    std::vector<glm::mat4> bind;
    bindPoseInModelSpace(*skeleton, bind);
    if (!findHumanoidRig(*skeleton, bind, m_rig) || m_rig.joint(HumanoidPart::LEFT_FOOT) < 0
        || m_rig.joint(HumanoidPart::RIGHT_FOOT) < 0)
    {
        m_rigProblem = "Will not walk: this skeleton is not a person's. It needs hips, legs and "
                       "feet with names that say so.";
    }
    else if (skeleton->m_joints.front().parentIndex >= 0
             || !isJointInBranch(*skeleton, m_rig.joint(HumanoidPart::HIPS), 0))
    {
        m_rigProblem = "Will not walk: the first joint of the skeleton is not the one that "
                       "carries the hips.";
    }
    else if (!isUpright(m_rig.up, m_rig.front))
    {
        m_rigProblem = NOT_UPRIGHT;
    }
}

const char* MotionMatchingComponent::problem() const
{
    const SkeletonAnimator* animator = findAnimator();
    if (!animator || !animator->getSkeleton() || animator->getSkeleton()->getJointCount() == 0)
    {
        return "Will not walk: there is no skeleton here. Add Motion Matching to the top object "
               "of an animated character.";
    }
    if (animator->getSkeleton() != m_rigSkeleton)
    {
        examineRig(animator->getSkeleton());
    }
    if (m_rigProblem)
    {
        return m_rigProblem;
    }
    const glm::mat3 toCharacter(jointSpaceToCharacter(*getOwner()));
    if (!isUpright(glm::normalize(toCharacter * m_rig.up),
                   glm::normalize(toCharacter * m_rig.front)))
    {
        return NOT_UPRIGHT;
    }
    const auto& clips = animator->getClips();
    const bool hasClip = std::any_of(clips.begin(), clips.end(), [this](const auto& clip)
    {
        return isMatchableClip(*clip, excludedClips);
    });
    if (!hasClip)
    {
        return "Will not walk: there is no clip left to play.";
    }
    if (m_shared && m_shared->hasFailed() && m_shared->isFor(*animator, excludedClips))
    {
        return "Will not walk: its clips could not be prepared. The log says why.";
    }
    return nullptr;
}

bool MotionMatchingComponent::prepare(MotionDatabaseCache& cache, JobSystem& jobs)
{
    SkeletonAnimator& animator = *findAnimator();
    if (m_driving && m_taken.lock().get() != &animator)
    {
        letGo();  // another animator has taken its place
    }
    if (!m_shared || !m_shared->isFor(animator, excludedClips))
    {
        letGo();
        m_shared = cache.get(animator, m_rig, excludedClips, jobs);
    }
    if (!m_shared->isReady())
    {
        return false;
    }
    if (!m_driving)
    {
        takeAnimator(animator);
    }
    return true;
}

void MotionMatchingComponent::takeAnimator(SkeletonAnimator& animator)
{
    m_playbackBefore = animator.getPlayback();
    m_taken = animator.getWeakHandle();
    // The travel goes to the entity, by advance(), so the pose must not hold it.
    animator.setRootMotionMode(RootMotionMode::APPLY_TO_TRANSFORM);
    animator.setRootMotionBone(0);
    animator.setLooping(true);
    m_matcher.setDatabase(m_shared->database);
    m_matcher.setAnimator(&animator);
    m_jointScale = glm::length(glm::vec3(jointSpaceToCharacter(*getOwner())[1]));
    float slowest = 0.0f;
    for (int i = 0; i < animator.getClipCount(); ++i)
    {
        const float speed = travelSpeedOf(i);
        if (speed > 0.0f && (slowest <= 0.0f || speed < slowest))
        {
            slowest = speed;
        }
    }
    m_matcher.setSlowestTravel(slowest);
    m_driving = true;
    m_interrupted = true;
}

void MotionMatchingComponent::letGo()
{
    m_groundSpeed = 0.0f;
    if (!m_driving)
    {
        return;
    }
    m_driving = false;
    m_matcher.setAnimator(nullptr);
    const std::shared_ptr<SkeletonAnimator> animator = m_taken.lock();
    m_taken.reset();
    if (!animator)
    {
        return;
    }
    animator->setDriven(false);
    const int matched = m_matcher.getPlayingClip();
    if (matched >= 0 && animator->getClip(animator->getActiveClipIndex())
                            == m_shared->clips[static_cast<std::size_t>(matched)])
    {
        m_playbackBefore.paused = animator->isPaused();
        animator->resumePlayback(m_playbackBefore);
        return;
    }
    // The clip is not the matcher's, so only how it plays is put back.
    animator->setRootMotionMode(m_playbackBefore.rootMotionMode);
    animator->setRootMotionBone(m_playbackBefore.rootMotionBone);
    animator->setSpeed(m_playbackBefore.speed);
    animator->setLooping(m_playbackBefore.looping);
}

bool MotionMatchingComponent::isRepeatedEvent(const PassedClipEvent& passed)
{
    // Shorter than from one step of a foot to its next in the fastest run.
    // TODO: revisit via Formula Workbench
    constexpr float REPEAT_SECONDS = 0.2f;
    const float sinceTransition = m_matcher.getTimeSinceTransition();
    for (const RecentEvent& recent : m_recentEvents)
    {
        // What one clip repeats by itself is meant.
        if (recent.passed.event && recent.age < REPEAT_SECONDS && recent.age >= sinceTransition
            && recent.passed.name() == passed.name())
        {
            return true;
        }
    }
    m_recentEvents[m_nextRecentEvent] = {passed, 0.0f};
    m_nextRecentEvent = (m_nextRecentEvent + 1) % m_recentEvents.size();
    return false;
}

void MotionMatchingComponent::reset()
{
    letGo();
    m_carried.reset();
    m_called = false;
    m_routeStarted = false;
    m_routeDone = false;
    standingHeight.reset();
}

void MotionMatchingComponent::showPose()
{
    if (m_driving)
    {
        m_matcher.applyPoseCorrections();
    }
}

MotionMatchingComponent::Wish MotionMatchingComponent::followRouteFrom(const glm::vec3& position,
                                                                       float scale, float deltaTime)
{
    if (route.empty() || m_routeDone || m_braking)
    {
        return {};
    }
    // Twice round at most: a route of one spot has nowhere to go.
    for (std::size_t tried = 0; tried <= route.size(); ++tried)
    {
        m_routeTarget = std::min(m_routeTarget, route.size() - 1);  // points can be taken away
        const MotionRoutePoint& point = route[m_routeTarget];
        const glm::vec3 turned = glm::angleAxis(m_routeYaw, glm::vec3(0.0f, 1.0f, 0.0f))
                               * glm::vec3(point.offset.x, 0.0f, point.offset.y);
        const glm::vec2 toGo = m_routeOrigin + groundOf(turned) - groundOf(position);
        const float distance = glm::length(toGo);
        const bool last = !loopRoute && m_routeTarget + 1 == route.size();
        if (last)
        {
            return landAt(toGo, point.speed, scale, deltaTime);
        }
        if (distance > CORNER_RADIUS + CORNER_SECONDS * m_groundSpeed)
        {
            return {toGo / distance, point.speed};
        }
        m_routeTarget = (m_routeTarget + 1) % route.size();
    }
    return {};
}

MotionMatchingComponent::Wish MotionMatchingComponent::landAt(const glm::vec2& toGo, float speed,
                                                              float scale, float deltaTime)
{
    // Told to stop, it still goes some way. The place where that ends moves just
    // as the wish says, without delay: it is led to the point in a straight line,
    // set down on it in the last frame, and then the character is told to stop.
    // Steering the character itself would let a fast one circle the point.
    const TrajectoryPredictor& predictor = m_matcher.getTrajectoryPredictor();
    const glm::vec2 left = toGo - predictor.getStoppingTravel() * scale;
    const float distance = glm::length(left);
    if (distance < 1.0e-3f)
    {
        m_braking = true;
        return {};
    }
    if (speed * deltaTime >= distance)
    {
        m_braking = true;
        speed = distance / deltaTime;
    }
    return {left / distance, speed};
}

MotionMatchingComponent::Wish MotionMatchingComponent::wishForStep(const glm::vec2& worldTravel,
                                                                   float deltaTime)
{
    const float length = glm::length(worldTravel);
    const float speed = length / deltaTime;
    return speed < CARRIED_STANDING_SPEED ? Wish{} : Wish{worldTravel / length, speed};
}

float MotionMatchingComponent::travelSpeedOf(int clipIndex) const
{
    const ClipSpan& span = m_shared->database->getClipSpan(clipIndex);
    const float speed = span.duration > 0.0f
        ? glm::length(groundOf(span.endRoot - span.startRoot)) / span.duration : 0.0f;
    return speed * m_jointScale < TRAVELLING_CLIP ? 0.0f : speed;
}

void MotionMatchingComponent::matchPlaybackSpeed(SkeletonAnimator& animator, float modelSpeed) const
{
    const float clipSpeed = travelSpeedOf(animator.getActiveClipIndex());
    animator.setSpeed(clipSpeed <= 0.0f
        ? 1.0f : glm::clamp(modelSpeed / clipSpeed, SLOWEST_PLAYBACK, FASTEST_PLAYBACK));
}

MotionMatchingComponent::Move MotionMatchingComponent::advance(
    float deltaTime, const glm::vec3& position, float yaw, float scale, bool mayWalk)
{
    SkeletonAnimator& animator = *findAnimator();
    if (!m_routeStarted)
    {
        m_routeStarted = true;
        m_routeDone = false;
        m_routeTarget = 0;
        m_routeOrigin = groundOf(position);
        m_routeYaw = yaw;
    }
    TrajectoryPredictor& predictor = m_matcher.getTrajectoryPredictor();
    if (m_interrupted)
    {
        m_braking = false;  // it may be elsewhere now
        predictor.reset(glm::vec2(0.0f), yaw);
    }
    else if (const float turned = std::remainder(yaw - m_yaw, 2.0f * glm::pi<float>());
             std::abs(turned) > 1.0e-5f)
    {
        predictor.turn(turned);  // by what it stands on, say; it walks on that way
    }
    if (m_interrupted || !animator.isPlaying()
        || animator.getActiveClipIndex()
               != m_matcher.getPlayingClip())
    {
        // It was just taken, or something else played a clip on it.
        m_matcher.restartFromPlaying();
    }
    m_interrupted = false;

    const std::optional<glm::vec2> carried =
        mayWalk ? std::exchange(m_carried, std::nullopt) : std::nullopt;
    Wish wish;
    if (carried)
    {
        wish = wishForStep(*carried, deltaTime);
        m_braking = false;
    }
    else if (mayWalk && !m_called)
    {
        wish = followRouteFrom(position, scale, deltaTime);
    }
    else
    {
        wish = mayWalk ? m_calledWish : Wish{};
        m_braking = false;
    }
    for (RecentEvent& recent : m_recentEvents)
    {
        recent.age += deltaTime;
    }
    const glm::vec2 before = predictor.getCurrentPosition();
    m_matcher.setCharacterYaw(yaw);
    m_matcher.update(wish.direction, wish.speed / scale, 0.0f, deltaTime);

    Move move;
    move.travel = (predictor.getCurrentPosition() - before) * scale;
    move.yaw = predictor.getFacingYaw();
    m_yaw = move.yaw;
    if (carried)
    {
        // Its feet keep to the step it takes, which the predictor is a little behind.
        move.travel = *carried;
        m_groundSpeed = glm::length(*carried) / deltaTime;
        matchPlaybackSpeed(animator, m_groundSpeed / scale);
        return move;
    }
    const float modelSpeed = glm::length(predictor.getCurrentVelocity());
    m_groundSpeed = modelSpeed * scale;
    if (wish.speed <= 0.0f && m_groundSpeed < STANDING_SPEED)
    {
        move.travel = glm::vec2(0.0f);  // it stands, and does not creep
        // A sharp turn has a still moment too, with a way yet to go.
        m_routeDone = m_routeDone
            || (m_braking && glm::length(predictor.getStoppingTravel()) * scale <= LAST_RADIUS);
    }
    matchPlaybackSpeed(animator, modelSpeed);
    return move;
}

} // namespace Vestige
