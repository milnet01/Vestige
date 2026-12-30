// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matching_component.h
/// @brief Component that walks an animated character about, choosing its clips by motion matching.
#pragma once

#include "animation/humanoid_rig.h"
#include "animation/motion_database_cache.h"
#include "animation/motion_matcher.h"
#include "animation/skeleton_animator.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief One point of a route on the ground.
struct MotionRoutePoint
{
    /// Metres from where the character stands when Play starts: x to its left,
    /// y ahead of it.
    glm::vec2 offset{0.0f};
    float speed = 1.2f;  ///< On the way to this point (m/s).

    bool operator==(const MotionRoutePoint& o) const
    {
        return offset == o.offset && speed == o.speed;
    }
};

/// @brief Walks a character about with matched animation.
///
/// Add it to the entity that has the SkeletonAnimator, the root of an animated
/// model. MotionMatchingSystem drives it, only while the scene plays. The
/// character follows its route, or what walk() last asked for, and shows the
/// moment of the model's own clips that fits its movement best.
///
/// The entity is moved by the wish, smoothed (TrajectoryPredictor), not by the
/// clips' root motion: a handful of clips holds no turns, starts or stops, and
/// only the speeds it was made at. The clip plays faster or slower to keep up,
/// so that feet slide little.
class MotionMatchingComponent : public Component
{
public:
    MotionMatchingComponent();
    ~MotionMatchingComponent() override;

    /// @brief Copies the settings. The copy starts its route where it stands.
    std::unique_ptr<Component> clone() const override;

    static constexpr std::size_t MAX_ROUTE_POINTS = 256;
    static constexpr std::size_t MAX_EXCLUDED_CLIPS = 256;
    static constexpr float MAX_OFFSET = 10000.0f;
    static constexpr float MAX_SPEED = 20.0f;

    /// @brief Where it walks by itself, point by point. Empty: it stands still.
    std::vector<MotionRoutePoint> route;

    /// @brief Whether it starts the route again after the last point.
    bool loopRoute = true;

    /// @brief Names of clips it never plays.
    std::vector<std::string> excludedClips;

    /// @brief Walks in a world direction until told otherwise; the route waits.
    /// @param worldDirection On the ground (x, z), of any length. Zero, or a
    ///        value that is not finite, makes it stand still.
    /// @param speed In m/s, up to MAX_SPEED.
    void walk(const glm::vec2& worldDirection, float speed);

    /// @brief Goes back to the route, to the point it was heading for.
    void followRoute() { m_called = false; }

    /// @brief Takes exactly this step in the next frame, in place of the route and
    ///        of walk(): for something that works out where the character goes, such
    ///        as CrowdSystem. Call it every frame; it lasts one. The clip and its
    ///        speed follow the step, and the character turns the way it goes.
    /// @param worldTravel On the ground (x, z), in metres. Zero makes it stand.
    void carry(const glm::vec2& worldTravel) { m_carried = worldTravel; }

    /// @brief True while a step given by carry() was not taken: the character is down,
    ///        paused, or something else moves it.
    bool isStepWaiting() const { return m_carried.has_value(); }

    /// @brief True once it stands at the last point of a route that does not loop.
    bool isRouteDone() const { return m_routeDone; }

    /// @brief How fast it moves over the ground now (m/s).
    float getGroundSpeed() const { return m_groundSpeed; }

    /// @brief True while it chooses the animator's clips.
    bool isMatching() const { return m_driving; }

    /// @brief The matcher, for reading.
    const MotionMatcher& getMatcher() const { return m_matcher; }

    /// @brief The database it uses, shared with its like. Null before Play.
    const std::shared_ptr<SharedMotionDatabase>& getDatabase() const { return m_shared; }

    /// @brief Why it will not walk, in words for the Inspector, or null.
    const char* problem() const;

    // --- For MotionMatchingSystem ---

    /// @brief How high the entity's origin is above the ground it stands on (m);
    ///        nothing until there was ground under it. Not saved.
    std::optional<float> standingHeight;

    /// @brief Gets the right database when the model or the choice of clips has
    ///        changed. Call only when there is no problem().
    /// @return True when the database can be used.
    bool prepare(MotionDatabaseCache& cache, JobSystem& jobs);

    /// @brief Corrects the pose the animator has just made. Call once per frame,
    ///        after the animator's update.
    void showPose();

    /// @brief Where the character goes in one frame.
    struct Move
    {
        glm::vec2 travel{0.0f};  ///< World space (x, z), in metres.
        float yaw = 0.0f;        ///< Its heading then (radians from +Z about +Y).
    };

    /// @brief Takes one step: picks the clip for the next frame and says where
    ///        the entity goes.
    /// @param position, yaw, scale Where the entity is in the world.
    /// @param mayWalk False makes it stand still, whatever it was told.
    Move advance(float deltaTime, const glm::vec3& position, float yaw, float scale, bool mayWalk);

    /// @brief True when a clip event only repeats, just after another clip was
    ///        taken, one the clip before had passed: both clips can hold the same
    ///        step. Call it once for every event the animator passed.
    bool isRepeatedEvent(const PassedClipEvent& passed);

    /// @brief Something else has the character for now: when advance() is called
    ///        again, it starts from standing.
    void interrupt() { m_interrupted = true; m_groundSpeed = 0.0f; }

    /// @brief Hands the animator back as it was, and with it the clip it played,
    ///        unless something else has played another one on it since. Does
    ///        nothing when not matching.
    void letGo();

    /// @brief letGo(), and the next play starts the route anew.
    void reset();

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    struct Wish
    {
        glm::vec2 direction{0.0f};
        float speed = 0.0f;
    };

    SkeletonAnimator* findAnimator() const;
    void examineRig(const std::shared_ptr<Skeleton>& skeleton) const;
    void takeAnimator(SkeletonAnimator& animator);
    Wish followRouteFrom(const glm::vec3& position, float scale, float deltaTime);
    /// The wish that brings it to rest at the last point of its route.
    /// @param toGo The way there, in the world.
    /// @param speed That of the way to the point (m/s).
    Wish landAt(const glm::vec2& toGo, float speed, float scale, float deltaTime);
    /// How fast a clip travels, in the joints' units per second; 0 for one that
    /// stays in place.
    float travelSpeedOf(int clipIndex) const;
    /// The wish that makes it look right while it is carried.
    static Wish wishForStep(const glm::vec2& worldTravel, float deltaTime);
    void matchPlaybackSpeed(SkeletonAnimator& animator, float modelSpeed) const;

    MotionMatcher m_matcher;
    std::shared_ptr<SharedMotionDatabase> m_shared;
    float m_jointScale = 1.0f;  ///< The joints' unit, in the entity's units.

    /// What the skeleton was found to be, looked up once per skeleton.
    mutable std::shared_ptr<Skeleton> m_rigSkeleton;
    mutable HumanoidRig m_rig;
    mutable const char* m_rigProblem = nullptr;

    bool m_driving = false;
    /// The animator it drives: that one can go first, or be replaced.
    std::weak_ptr<SkeletonAnimator> m_taken;
    bool m_interrupted = false;
    AnimatorPlayback m_playbackBefore;  ///< What the animator did before it was taken.

    std::optional<glm::vec2> m_carried;  ///< The step carry() asked for.

    bool m_called = false;  ///< walk() has replaced the route.
    Wish m_calledWish;

    bool m_routeStarted = false;
    bool m_routeDone = false;
    bool m_braking = false;  ///< Told to stop, it will stand at the last point.
    glm::vec2 m_routeOrigin{0.0f};
    float m_routeYaw = 0.0f;
    std::size_t m_routeTarget = 0;

    /// The latest events, for isRepeatedEvent().
    struct RecentEvent
    {
        PassedClipEvent passed;
        float age = 0.0f;  ///< Seconds.
    };
    std::array<RecentEvent, 8> m_recentEvents;
    std::size_t m_nextRecentEvent = 0;

    float m_yaw = 0.0f;  ///< Heading advance() last gave.
    float m_groundSpeed = 0.0f;

    static std::atomic<int> s_liveCount;
};

} // namespace Vestige
