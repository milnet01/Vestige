# Subsystem Specification — `engine/animation`

## Header

| Field | Value |
|-------|-------|
| Subsystem | `engine/animation` |
| Status | `shipped` |
| Spec version | `1.0` |
| Last reviewed | `2026-04-28` (initial draft — pending cold-eyes review) |
| Owners | `milnet01` |
| Engine version range | `v0.1.0+` (Phase 7A foundation; A-series audit fixes shipped 2026-04-27) |

---

## 1. Purpose

`engine/animation` is the CPU side of the engine's animation pipeline: it owns the data types and runtime that turn a glTF skin + clips into per-bone matrices ready for the renderer's GPU skinning, plus the orthogonal helpers — sprite-sheet animation for 2D, property tweens, easing curves, morph-target weight blending, and Inverse Kinematics (IK) solvers (analytic two-bone, look-at, foot — no Forward And Backward Reaching IK (FABRIK) or Cyclic Coordinate Descent (CCD) chains today; see §14 / §15).

It exists as its own subsystem because every one of those primitives is consumed by code in `engine/scene` (component-driven runtime), `engine/renderer` (skinning + morph deformation in shaders), `engine/utils/gltf_loader` (asset-side construction), and the `CharacterSystem` / `SpriteSystem` domain wrappers — pulling the math into any one of those subsystems would force the others to depend on it sideways.

For the engine's primary use case — first-person walkthroughs of biblical structures — animation is the path that makes the High Priest's vestments swing, the Tabernacle's veil draw, and any future non-player character (NPC) walk. It is not the primary load-bearing subsystem of an architectural walkthrough, but the engine targets broader games as a secondary use case (per CLAUDE.md), and `engine/animation` is the foundation those games stand on.

**Motion matching.** `MotionMatchingComponent` on the entity with the `SkeletonAnimator` makes a character walk: along a saved route, or where `walk(direction, speed)` says. Ten times a second `MotionMatcher` looks for the frame of the model's own clips whose pose and movement ahead fit best, and plays on from there. `MotionMatchingSystem` (`engine/systems/`) drives it, in Play only. A `TrajectoryPredictor` moves the entity rather than the clips' root motion, because a small clip set holds no turns, starts or stops; the clip's playback speed follows the character's.

**Clip events.** A clip can hold named instants, such as a footstep. The glTF loader reads them from an animation's `extras.bonedry.events`: a list of `{name, time, value}`. The animator lists those it passes in each update, and `AnimationEventSystem` publishes them as `AnimationClipEvent`.

**Faces.** `FacialAnimationComponent` gives a model with ARKit-named blend shapes an expression, blinks and a gaze; `LipSyncComponent` beside it moves the mouth, following the entity's `AudioSourceComponent` or a cue track on its own clock. `FacialAnimationSystem` (`engine/systems/`) drives both each frame, and the shapes of all meshes with blend shapes at or below that entity by their names, after the animators have posed and AudioSystem has run. `FacialAnimator`, `EyeController`, `LipSyncPlayer`, `AudioAnalyzer` and `VisemeMap` do the work behind them.

## 2. Scope

| In scope | Out of scope |
|----------|--------------|
| `Skeleton`, `Joint` — joint hierarchy + inverse bind matrices + Depth-First Search (DFS) update order | glTF parsing into these types — `engine/utils/gltf_loader` |
| `AnimationClip`, `AnimationChannel` — keyframe data; STEP / LINEAR / CUBICSPLINE interpolation | Asset I/O / disk loading — `engine/utils/gltf_loader` constructs them |
| `AnimationSampler` (free functions) — interpolate one channel at one time | Long-running clip authoring tools — N/A |
| `SkeletonAnimator` (`Component`) — playback, crossfade blend, root motion, morph weight sampling | Skin deformation in vertex shader — `assets/shaders/scene.vert` + `engine/renderer` |
| `AnimationStateMachine` — data-driven states + parameterised transitions driving a `SkeletonAnimator` | Visual state-graph editor UI — not yet built |
| `IK solvers` — analytic two-bone, look-at, foot IK | Ragdolls — `engine/physics/ragdoll_component.h`; hand-on-prop attachment — not yet built |
| `skeleton_pose.h` — bind poses and pose blending; `findHumanoidRig` — a humanoid's parts, up and front from its joint names and places | Retargeting a clip to another skeleton — not yet built |
| `MorphTargetData` + `blendMorphPositions` / `blendMorphNormals` (CPU spec) | GPU morph SSBO upload + vertex-shader blending — `engine/renderer/mesh.{h,cpp}` (binding 3) |
| `Tween`, `TweenManager` (`Component`) — float / vec3 / vec4 / quat property animation with easing + events | Animation-curve editor — N/A |
| `EaseType` + Penner easings + `CubicBezierEase` (CSS-style control points) | Spline curve types beyond cubic bezier — `engine/utils/spline.h` |
| `SpriteAnimation` (Aseprite-compatible per-frame-duration clips) | Sprite atlas / texture binding — `engine/renderer/sprite_*` |
| Root motion extraction (delta translation + rotation per frame) | Applying delta to the entity transform — caller's policy |
| Motion matching — features, database, search, transitions, mirroring, a character's route | Moving the entity and keeping it to the ground — `engine/systems/motion_matching_system.h` |
| Clip events — holding them, and listing those an update passed | Reading them from glTF — `engine/utils/gltf_loader`; publishing them — `engine/systems/animation_event_system.h` |
| Pose blending (single crossfade at a time) | Multi-track blend trees, additive layers, layered IK rigs — deferred (see §15) |
| Inverse kinematics analytic solvers | Iterative FABRIK / CCD chains — N/A; see §14 references and §15 |

## 3. Architecture

```
                   glTF on disk
                        │
                        ▼
              engine/utils/gltf_loader
              (loadSkin, loadAnimations,
               loadMorphTargets)
                        │ owns
                        ▼
           ┌────────────────────────────┐
           │  Skeleton (shared_ptr)     │
           │  AnimationClip (shared_ptr)│  ◄────── engine/resource/Model
           │  MorphTargetData           │
           └────────────────────────────┘
                        │ refs
                        ▼
        ┌─────────────────────────────────────┐
        │   SkeletonAnimator (Component)      │
        │   ┌──────────────────────────────┐  │
        │   │ advance + sample (per chan)  │  │ ── animation_sampler ──┐
        │   │   ↓                          │  │                        │
        │   │ (optional crossfade blend)   │  │                        ▼
        │   │   ↓                          │  │             AnimationClip
        │   │ extractRootMotion()          │  │             (channels)
        │   │   ↓                          │  │
        │   │ computeBoneMatrices()        │  │
        │   │   (DFS via m_updateOrder)    │  │
        │   └──────────────────────────────┘  │
        │   m_boneMatrices ──┐  m_morphWts ──┐│
        └────────────────────┼───────────────┼┘
                             │               │
                             ▼               ▼
                      engine/renderer (GPU skinning + morph SSBO)

   AnimationStateMachine ─── drives ──▶ SkeletonAnimator::crossfadeToIndex

   TweenManager (Component) ─── ticks N Tweens ─── writes float/vec3/vec4/quat targets

   SpriteAnimation ─── owned by ──▶ SpriteComponent ─── SpriteSystem renders frame name

   IK solvers (free functions) ─── caller passes in joint state, gets corrected local rots ──▶
       caller writes back into SkeletonAnimator local pose (IKComponent does it)
```

Key abstractions:

| Abstraction | Type | Purpose |
|-------------|------|---------|
| `Joint` | struct | Name, parent index, inverse bind matrix, local bind transform. `engine/animation/skeleton.h:17` |
| `Skeleton` | class | Joint forest + DFS pre-order `m_updateOrder` (audit A1). `engine/animation/skeleton.h:26` |
| `AnimationChannel` | struct | One channel: joint index, target path (T/R/S/W), interpolation, timestamps, packed values. `engine/animation/animation_clip.h:32` |
| `AnimInterpolation` | enum | `STEP` / `LINEAR` / `CUBICSPLINE`. `engine/animation/animation_clip.h:15` |
| `AnimTargetPath` | enum | `TRANSLATION` / `ROTATION` / `SCALE` / `WEIGHTS`. `engine/animation/animation_clip.h:23` |
| `AnimationClip` | class | Named bag of channels + cached duration. `engine/animation/animation_clip.h:45` |
| `sampleVec3 / sampleQuat` | free functions | Stateless single-channel evaluators; binary-search keyframe lookup. `engine/animation/animation_sampler.h:20,26` |
| `SkeletonAnimator` | class (`Component`) | Per-entity playback driver — owns pose buffers, runs sampler, blends crossfade, walks hierarchy. `engine/animation/skeleton_animator.h:35` |
| `RootMotionMode` | enum | `IGNORE` / `APPLY_TO_TRANSFORM`. `engine/animation/skeleton_animator.h:23` |
| `ClipEvent` / `PassedClipEvent` | structs | A named instant of a clip, and one that an update passed, with its name's other side for a mirrored pose. `animation_clip.h`, `skeleton_animator.h` |
| `MotionMatchingComponent` | class (`Component`) | A character's route, wish and excluded clips; owns its matcher and trajectory. `motion_matching_component.h` |
| `MotionDatabaseCache` | class | Builds a model's `MotionDatabase` on a worker, once for all characters with the same clips. `motion_database_cache.h` |
| `MotionDatabase` / `FeatureSchema` / `FeatureExtractor` | classes | Clips sampled at a fixed rate, mirrored too, with a normalised feature row per frame. `motion_database.h`, `feature_vector.h` |
| `KDTree` | class | Nearest-row search; scans every row below `MIN_FRAMES_FOR_TREE`. `kd_tree.h` |
| `MotionMatcher` | class | Searches at an interval, plays the match, blends the change away, mirrors the pose. `motion_matcher.h` |
| `TrajectoryPredictor` / `Inertialization` / `MirrorGenerator` / `MotionPreprocessor` | classes | Damped velocity and facing; decaying pose offsets; left-right swaps; clip clean-up. |
| `AnimationStateMachine` | class | States + parameterised transitions; drives a `SkeletonAnimator` via `crossfadeToIndex`. `engine/animation/animation_state_machine.h:61` |
| `TwoBoneIKRequest / Result` + `solveTwoBoneIK` | structs + free function | Analytic two-bone IK with pole vector (audit A4). `engine/animation/ik_solver.h:19,37,47` |
| `LookAtIKRequest / Result` + `solveLookAtIK` | structs + free function | Look-at with max-angle clamp. `engine/animation/ik_solver.h:54,68,76` |
| `FootIKRequest / Result` + `solveFootIK` | structs + free function | Two-bone IK to ground point + ankle alignment + pelvis offset; no component calls it yet. `engine/animation/ik_solver.h:83,107,118` |
| `MorphTarget / MorphTargetData` | structs | Per-vertex deltas (positions / normals / tangents) + default weights. `engine/animation/morph_target.h:20,30` |
| `blendMorphPositions / blendMorphNormals` | free functions | CPU reference blend (the GPU runtime is in `engine/renderer/mesh`). `engine/animation/morph_target.h:50,63` |
| `EaseType` | enum | 32 Penner easings + `LINEAR` / `STEP`. `engine/animation/easing.h:14` |
| `evaluateEasing` | free function | `EaseType + t → eased t`. `engine/animation/easing.h:37` |
| `CubicBezierEase` | class | CSS-style cubic bezier (Newton-Raphson solve x(t)=input, by halving where the curve is too flat for that). `engine/animation/easing.h:46` |
| `Tween` | class | One float / vec3 / vec4 / quat property animation; builder API; events at normalised times. `engine/animation/tween.h:40` |
| `TweenManager` | class (`Component`) | Owns + ticks a vector of `Tween`s; cancels by target pointer. Moves its entity's position, rotation or scale, from an inspector setting or a script node. `engine/animation/tween.h:159` |
| `SpriteAnimation` | class | Aseprite-compatible per-frame-duration clip player; forward / reverse / ping-pong. `engine/animation/sprite_animation.h:51` |

## 4. Public API

10 public headers — past the template's 7-header threshold, so this section follows the **facade-by-header pattern**: one code block per public header showing types + headline functions, with `// see <header> for full surface` pointers where the public surface is wider than the snippet shows.

```cpp
// animation/skeleton.h
struct Joint { /* name, parentIndex, inverseBindMatrix, localBindTransform */ };
class Skeleton {
public:
    int  getJointCount() const;
    int  findJoint(const std::string& name) const;        // -1 if missing
    void buildUpdateOrder();                              // DFS pre-order; idempotent
    static constexpr int MAX_JOINTS = 128;
    std::vector<Joint> m_joints;
    std::vector<int>   m_rootJoints;
    std::vector<int>   m_updateOrder;                     // populated by buildUpdateOrder
};
```

```cpp
// animation/animation_clip.h
enum class AnimInterpolation { STEP, LINEAR, CUBICSPLINE };
enum class AnimTargetPath    { TRANSLATION, ROTATION, SCALE, WEIGHTS };
struct AnimationChannel {
    int               jointIndex = -1;     // -1 for WEIGHTS (mesh-targeted)
    AnimTargetPath    targetPath;
    AnimInterpolation interpolation;
    std::vector<float> timestamps;         // ascending, seconds
    std::vector<float> values;             // packed 3/4/(3*N) floats per key
};
class AnimationClip {
public:
    float              getDuration() const;
    const std::string& getName() const;
    void               computeDuration();
    std::string        m_name;
    std::vector<AnimationChannel> m_channels;
    float              m_duration = 0.0f;
    std::vector<ClipEvent> m_events;      // sorted by time: {time, name, mirroredName, value}
};
```

```cpp
// animation/animation_sampler.h  — stateless
glm::vec3 sampleVec3(const AnimationChannel&, float time);   // STEP / LINEAR / CUBICSPLINE
glm::quat sampleQuat(const AnimationChannel&, float time);   // Spherical Linear Interpolation (SLERP) for LINEAR; double-cover fix for CUBICSPLINE (audit A2)
```

```cpp
// animation/skeleton_animator.h  — Component
enum class RootMotionMode { IGNORE, APPLY_TO_TRANSFORM };
class SkeletonAnimator : public Component {
public:
    // Lifecycle
    void update(float dt) override;
    std::unique_ptr<Component> clone() const override;

    // Skeleton + clips (shared between instances)
    void setSkeleton(std::shared_ptr<Skeleton>);
    void addClip   (std::shared_ptr<AnimationClip>);
    int  getClipCount() const;
    const std::shared_ptr<AnimationClip>& getClip(int) const;     // returns null sp if Out Of Range (OOR)

    // Playback
    void  play       (const std::string& clipName);                // restart from 0
    void  playIndex  (int index);
    void  stop();
    void  setPaused  (bool); bool isPaused()  const;
    void  setLooping (bool); bool isLooping() const;
    void  setSpeed   (float); float getSpeed() const;
    bool  isPlaying  () const;
    float getCurrentTime() const;
    int   getActiveClipIndex() const;

    // Crossfade (single source → target; sourceClipIndex == -1 means frozen pose)
    void crossfadeTo     (const std::string& clipName, float duration);
    void crossfadeToIndex(int index, float duration);
    bool isCrossfading() const;

    // Root motion (delta accumulated in update(); caller applies)
    void          setRootMotionMode(RootMotionMode);
    RootMotionMode getRootMotionMode() const;
    void          setRootMotionBone(int);
    glm::vec3     getRootMotionDeltaPosition() const;
    glm::quat     getRootMotionDeltaRotation() const;

    // Clip events the last update passed; a seek passes none
    const std::vector<PassedClipEvent>& getPassedEvents() const;

    // Driven from outside (motion matching): IK waits for finishDrivenPose()
    void setDriven(bool); bool isDriven() const;

    // Output
    const std::vector<glm::mat4>& getBoneMatrices() const;        // one per joint, ready for GPU
    bool                          hasBones() const;

    // Morph weights (sampled from WEIGHTS channels OR set procedurally)
    // One set for each mesh with blend shapes, by its id: Mesh::getMorphSet()
    const std::vector<float>& getMorphWeights(std::uint64_t morphSet = 0) const;
    void setMorphWeight(int index, float weight, std::uint64_t morphSet = 0);
    void setMorphTargetCount(int count, std::uint64_t morphSet = 0);
};
```

```cpp
// animation/motion_matching_component.h  — Component; see header for full surface
struct MotionRoutePoint { glm::vec2 offset; float speed; };   // metres to its left and ahead, m/s
class MotionMatchingComponent : public Component {
public:
    std::vector<MotionRoutePoint> route;                      // from where it starts
    bool loopRoute = true;
    std::vector<std::string> excludedClips;
    void walk(const glm::vec2& direction, float speed);       // world x/z; replaces the route
    void carry(const glm::vec2& worldTravel);                 // this frame's exact step, from CrowdSystem
    bool isStepWaiting() const;                               // the last one was not taken: down, or paused
    void followRoute();
    bool isRouteDone() const;
    bool isMatching() const;
    const char* problem() const;                              // null when it can walk
};
```

```cpp
// animation/animation_state_machine.h
enum class AnimCompareOp { GREATER, LESS, GREATER_EQ, LESS_EQ, EQUAL, NOT_EQUAL };
struct AnimTransitionCondition { std::string paramName; AnimCompareOp op; float threshold; };
struct AnimState                { std::string name; int clipIndex; float playbackSpeed; bool loop; };
struct AnimTransition           { int fromState; int toState; float crossfadeDuration; float exitTime;
                                  std::vector<AnimTransitionCondition> conditions; };
class AnimationStateMachine {
public:
    int  addState(const AnimState&);
    void addTransition(const AnimTransition&);
    int  getStateCount() const;
    const AnimState& getState(int) const;
    void setFloat  (const std::string&, float);
    void setBool   (const std::string&, bool);   // stored as 0/1 in m_params
    void setTrigger(const std::string&);          // one-shot; consumed by the firing transition
    float getFloat (const std::string&) const;
    bool  getBool  (const std::string&) const;
    void  start    (SkeletonAnimator&);
    void  update   (SkeletonAnimator&, float deltaTime);
    int               getCurrentStateIndex() const;
    const std::string& getCurrentStateName() const;
    bool              isRunning() const;
};
```

```cpp
// animation/ik_solver.h  — analytic, stateless
TwoBoneIKResult solveTwoBoneIK(const TwoBoneIKRequest&);
LookAtIKResult  solveLookAtIK (const LookAtIKRequest&);
FootIKResult    solveFootIK   (const FootIKRequest&);   // wraps two-bone + ankle alignment
```

```cpp
// animation/morph_target.h
struct MorphTarget    { std::string name; std::vector<glm::vec3> positionDeltas, normalDeltas, tangentDeltas; };
struct MorphTargetData{ std::vector<MorphTarget> targets; std::vector<float> defaultWeights; size_t vertexCount; };
void blendMorphPositions(const MorphTargetData&, const std::vector<float>& weights,
                         const std::vector<glm::vec3>& base, std::vector<glm::vec3>& out);
void blendMorphNormals  (const MorphTargetData&, const std::vector<float>& weights,
                         const std::vector<glm::vec3>& base, std::vector<glm::vec3>& out);
```

```cpp
// animation/easing.h
enum class EaseType : uint8_t { LINEAR, STEP, EASE_IN_QUAD, ..., EASE_IN_OUT_BOUNCE, COUNT };
float       evaluateEasing(EaseType, float t);          // t in [0,1]; some types overshoot
const char* easeTypeName  (EaseType);
class CubicBezierEase {
public:
    CubicBezierEase(float x1, float y1, float x2, float y2);  // CSS cubic-bezier control points
    float evaluate(float t) const;                            // Newton-Raphson, then bisection where that stalls
};
```

```cpp
// animation/tween.h  — Tween + TweenManager(Component)
class Tween {
public:
    enum class TargetType : uint8_t { FLOAT, VEC3, VEC4, QUAT };
    static Tween floatTween(float*,   float,             float,             float dur, EaseType=LINEAR);
    static Tween vec3Tween (glm::vec3*, const glm::vec3&, const glm::vec3&, float dur, EaseType=LINEAR);
    static Tween vec4Tween (glm::vec4*, const glm::vec4&, const glm::vec4&, float dur, EaseType=LINEAR);
    static Tween quatTween (glm::quat*, const glm::quat&, const glm::quat&, float dur, EaseType=LINEAR);  // slerp
    Tween& setPlayback (TweenPlayback);     // ONCE / LOOP / PING_PONG
    Tween& setDelay    (float seconds);
    Tween& setEase     (EaseType);
    Tween& setCustomEase(float x1,float y1,float x2,float y2);
    Tween& onComplete  (std::function<void()>);
    Tween& onLoop      (std::function<void()>);
    Tween& addEvent    (float normalisedTime, std::function<void()>);
    void  update(float dt); void pause(); void resume(); void stop(); void restart();
    bool  isFinished() const; bool isPaused() const; float getProgress() const;
};
class TweenManager : public Component {
public:
    Tween& add        (Tween);
    void   cancelTarget(void* target);
    void   cancelAll  ();
    size_t activeTweenCount() const;
    size_t storedTweenCount() const;                          // finished ones too, until update() removes them
    TransformTweenSettings startTween;                        // set in the inspector; runs when Play starts
    void   tweenTransform(TransformProperty, const glm::vec3& to, float duration,
                          EaseType = EaseType::LINEAR, TweenPlayback = TweenPlayback::ONCE);
    void   cancelTransformTweens();
};
```

```cpp
// animation/sprite_animation.h
struct SpriteAnimationFrame { std::string name; float durationMs = 100.0f; };
enum class SpriteAnimationDirection { Forward, Reverse, PingPong };
struct SpriteAnimationClip  { std::string name; std::vector<SpriteAnimationFrame> frames;
                              SpriteAnimationDirection direction = Forward; bool loop = true; };
class SpriteAnimation {
public:
    void        addClip(SpriteAnimationClip);
    std::size_t clipCount() const;
    const SpriteAnimationClip* findClip(const std::string&) const;
    void  play(const std::string& clipName);                  // resets to first frame
    void  stop();
    void  tick(float deltaTimeSeconds);                       // no-op when stopped
    const std::string& currentFrameName() const;
    int   currentFrameIndex() const;                          // -1 if none
    float currentFrameElapsedMs() const;
    bool  isPlaying() const;
    bool  advancedLastTick() const;                           // cleared next tick
};
```

**Non-obvious contract details:**

- **Time and angles are in radians and seconds at every API boundary** (CODING_STANDARDS §27). `AnimationChannel::timestamps` are seconds; `LookAtIKRequest::maxAngle` is radians; `SpriteAnimationFrame::durationMs` is the deliberate exception (Aseprite's exporter writes ms — converting on import would lose the round-trip property).
- **`Skeleton::buildUpdateOrder()` MUST be called after `m_joints` and `m_rootJoints` are populated.** glTF's `skin.joints` array is not required to be parent-before-child; iterating storage order produced silent corruption pre-A1. `gltf_loader::loadSkin` calls it; hand-built skeletons in tests must call it themselves.
- **`SkeletonAnimator` shares its `Skeleton` and `AnimationClip`s via `std::shared_ptr` across instances.** Only the per-instance pose buffers (`m_localTranslations`, `m_globalTransforms`, `m_boneMatrices`, `m_morphWeights`, source crossfade buffers) are owned by the animator. `clone()` deep-copies the pointer state (skeleton + clips remain shared), allocates fresh pose buffers, resets `m_currentTime` to 0.
- **`crossfadeTo` keeps advancing the source clip during the blend** — the source's own playback time progresses by `dt * speed`, so if you crossfade out of a walk the source walk keeps walking until the blend completes. A fade that starts in the middle of another, or after a one-shot clip has ended, starts from the pose that shows, which then holds still (`m_sourceClipIndex == -1`).
- **`AnimationStateMachine::update` evaluates one transition per frame.** Transitions are checked in declaration order; first one whose conditions are all true (AND logic) and whose `exitTime` constraint passes fires. `exitTime` is the share of the clip that has been played, forward or backward, in its first pass: once a looping clip has been through a round, every exit time has passed. `setTrigger` is consumed when a transition that references the trigger fires.
- **Root motion delta is computed AFTER sampling/blending and BEFORE bone-matrix computation.** `extractRootMotion` takes the root bone's X/Z travel and its turn about the vertical axis out of the local pose, so that the mesh stays centred and faces ahead; the caller applies the delta to the entity transform. Vertical, horizontal and the delta's units are the entity's, whatever way the model file holds the skeleton. While one clip fades into another, the delta blends the step each clip's own root takes, so a gap between the two roots is no travel. The root keeps its height, its lean and its bind-pose rotation.
- **A joint the playing clip has no channel for shows its bind pose**, whatever clip played before. **A blend shape that clip has no channel for** goes back to its mesh's rest weight (`AnimationChannel::restWeights`) when an earlier clip drove it. A weight that no clip drove keeps what the face or lip sync set.
- **Who poses a character.** While motion matching drives the animator (`isDriven`), it wins over an `AnimationStateMachineComponent`, which starts afresh once let go, and over any clip played by hand. A limp ragdoll wins over motion matching; while a character gets up it stands still. IK bends the pose last. An animator that is paused or switched off pauses the walk.
- **Motion matching works without a character controller**: it follows the ground up and down small steps, but walks through walls, and past an edge with no ground within reach it walks on through the air.
- **WEIGHTS channels have `jointIndex == -1`** (they target the mesh, not a joint). Sampler in `SkeletonAnimator::advanceAndSample` interpolates them inline and writes into `m_morphWeights` — no separate API call required.
- **`Tween` is move-only.** `TweenManager::add` takes by value (move-construction), returns a reference into its internal vector. The reference can dangle if more tweens are added subsequently and the vector reallocates — chain configuration calls in one statement (`mgr.add(t).setDelay(0.5f).onComplete(...)`).
- **A tween of the entity's transform** (`tweenTransform`) replaces the one already moving that property. Such tweens run only while the scene plays and end with the component or its entity, so none writes to an entity that is gone. A copy of the component takes the `startTween` setting, not the running tweens. The script nodes `TweenPosition`, `TweenRotation`, `TweenScale` and `StopTweens` call it.
- **`evaluateEasing` for `EASE_*_ELASTIC` / `EASE_*_BACK` deliberately overshoots [0,1].** Callers that animate a clamped-range target must clamp themselves.
- **`SpriteAnimation::play(name)` always resets to the first frame**, even if `name` is the currently-playing clip — call `isPlayingClip(name)` first if you want to preserve playback state across identical transitions (e.g. running into a transition that re-asserts "run").
- **IK solvers are stateless and analytic.** They do not mutate the input request; they return a result struct. `IKComponent::apply` writes the corrected rotations of a two-bone or look-at solve back into the animator, which calls it after sampling a pose; any other caller does so itself. For a look-at it works out which way the joint faces from the bind pose, in which the character faces +Z. Its target is in the world, its pole vector in the entity's space.
- **The joints are in the space of the mesh they pose**, which a model file may turn, scale or move inside the character. `engine/scene/joint_space.h` alone says where that is; IK, root motion, motion matching, ragdolls and dismemberment ask it. The loader puts all skinned meshes of a model in that one space, whatever nodes they hang from.

**Stability:** the facade above is semver-respecting for `v0.x`. `SkeletonAnimator` exposes its pose-buffer members and `m_clips` as public for the loader's convenience (a smell — the renderer reads `getBoneMatrices()` only, but `gltf_loader` mutates `m_clips` via `addClip`); migrating to a friend-class or builder is on the open-questions list. Audit-driven changes since `v0.1.0` (A1 / A2 / A4 / A5) were behaviour-preserving for correct inputs and behaviour-changing for inputs that previously hit the bugs.

## 5. Data Flow

**Asset → runtime, one-time per model:**

1. `engine/utils/gltf_loader::loadSkin` populates `Skeleton::m_joints` + `m_rootJoints`, with the transforms of plain nodes above or between joints put into the joints' own, then calls `buildUpdateOrder()` (audit A1).
2. `loadAnimations` walks every glTF animation, builds `AnimationChannel`s with timestamps + packed values, for joints (under those same nodes) and for blend shapes, calls `AnimationClip::computeDuration()`.
3. `loadMorphTargets` populates `MorphTargetData`.
4. The owning `Model` (`engine/resource/model.h`) holds `shared_ptr<Skeleton>` + `vector<shared_ptr<AnimationClip>>` + `MorphTargetData`.
5. Scene instantiates an entity, attaches a `SkeletonAnimator` component, calls `setModel(assetPath, skeleton, clips)` → allocates pose buffers from bind pose. A saved scene keeps the model's path and the `AnimatorPlayback` (clip, time, speed and the rest), and `setPlayback` poses the skeleton from it on load.

**Per-frame, per `SkeletonAnimator` (`update(dt)`):**

1. Early-out if not playing / paused / no active clip — also clears `m_rootMotionDelta*`. With root motion on, a held pose is made again when the mesh's turn or scale in the entity changed since it was made, as after a scene load or a copy.
2. **Single-clip path:** `advanceAndSample(activeClip, m_currentTime, dt, m_localTranslations, m_localRotations, m_localScales)`. WEIGHTS channels write into their mesh's set of `m_morphSets` inline.
3. **Crossfade path:** `advanceAndSample` the source clip into source buffers, then the target clip into primary buffers, then per-bone blend `mix(src, tgt, blendFactor)` for T/S and `slerp` for R. When `blendFactor >= 1` the crossfade ends.
4. List the clip events between the old and the new clip time, loops included, in the order they were passed.
5. Non-looping clip past its end, or past its start when played backward → `m_playing = false` (not during a crossfade). A `setSpeed()` that leads away from that edge sets it going again, also after `setPlayback()`, `resumePlayback()` or a seek to where it is. A clip started with a negative speed that does not loop begins at its end.
6. `extractRootMotion()` — store the step the clip's root took; take the root's X/Z travel and turn out of the local pose so the mesh stays centred.
7. `computeBoneMatrices()` — iterate `m_skeleton->m_updateOrder` (DFS pre-order, audit A1); each joint's global = parent's global × local Translation/Rotation/Scale (TRS); bone matrix = global × inverse-bind.

**State machine driving an animator (`update(animator, dt)`):**

1. Walk transitions; first one with `fromState ∈ {currentState, ANY}` whose `evaluateTransition` returns true fires.
2. `evaluateTransition`: `exitTime` against the share of the source clip played (`getClipProgress`), then AND of all conditions (`evaluateCondition` reads `m_params` / `m_triggers`).
3. On fire: `animator.crossfadeToIndex(targetState.clipIndex, transition.crossfadeDuration)`, `animator.setSpeed/setLooping`, consume any triggers referenced by the conditions.
4. Only one transition per frame.

**Renderer consumption:** `engine/renderer` reads `SkeletonAnimator::getBoneMatrices()` (max 128, `Skeleton::MAX_JOINTS`) and uploads to a bone-matrix Shader Storage Buffer Object (SSBO); reads `getMorphWeights()` of the mesh's own set and uploads the non-zero ones via a uniform array (`u_activeMorphs[]`: target index, weight, previous weight) plus binds the morph SSBO at binding 3; with no animator weights the mesh is drawn with its file's default weights. On Mesa, an always-bound dummy SSBO at binding 3 satisfies driver validation when the mesh has no morphs (per project memory `feedback_mesa_sampler_binding`).

**Sprite animation drive:** `SpriteComponent::update(dt)` → `animation->tick(dt)` → renderer reads `currentFrameName()` to look up the atlas entry. No SSBO involved.

**Tween drive:** `Scene::update(dt)` walks the component tree; `TweenManager::update(dt)` starts `startTween` on its first update, then ticks every owned `Tween`, fires `onComplete`/`onLoop`/event callbacks at normalised-time crossings, and removes finished ones. A tween that a callback cancels fires no `onComplete`. In the editor's Edit mode tweens stand still.

**Exception path:** asset version drift surfaces at load time, not runtime — `gltf_loader` rejects malformed clips before they reach `engine/animation`. At runtime the sampler tolerates empty channels (returns identity / zero), out-of-range joint indices (skips), and zero-duration clips (a still pose). No exceptions cross the API boundary.

## 6. CPU / GPU placement

Per CLAUDE.md Rule 7. Animation is a CPU/GPU split: pose evaluation and bone-matrix derivation run on the CPU; deformation runs on the GPU.

| Workload | Placement | Reason |
|----------|-----------|--------|
| Per-channel keyframe interpolation (`sampleVec3` / `sampleQuat`) | CPU (main thread) | Branching per interpolation type; binary-search lookup; per-bone, not per-vertex. Cost scales with `O(joints × channels)` ≈ low hundreds, not vertex count. |
| Crossfade pose blend (per-bone slerp / lerp) | CPU (main thread) | Same reason — per-bone, ≤ 128 joints. |
| Joint-hierarchy walk + bone-matrix multiply | CPU (main thread) | Sparse / pointer-chasing through parent indices; sequential dependency (parent before child). Suits CPU; not data-parallel without restructuring. |
| Linear blend skinning (per-vertex deformation) | **GPU** (vertex shader, `assets/shaders/scene.vert`) | Per-vertex × bones-per-vertex; the textbook GPU workload. |
| Morph-target deformation (per-vertex weighted delta sum) | **GPU** (vertex shader; deltas in SSBO at binding 3, non-zero weights as a uniform array, up to `Mesh::MAX_MORPH_TARGETS`) | Per-vertex × targets; data-parallel; same heuristic as skinning. |
| `blendMorphPositions / blendMorphNormals` (CPU spec) | CPU | **Reference / spec only.** Used by `tests/test_morph_target.cpp` to pin the expected blend semantics; NOT called per-frame in production. The runtime path is the GPU vertex shader. |
| IK solvers | CPU (main thread, on-demand) | Branching, sparse, per-character (not per-vertex). |
| Motion matching search and pose correction | CPU (main thread) | Ten searches a second per character, branchy, and the result is needed at once. |
| Motion database build | CPU (`JobSystem` worker) | Once per model; too long for a frame. |
| Sprite animation tick | CPU (main thread) | Scalar bookkeeping; one frame per sprite per frame. |
| Tween tick | CPU (main thread) | Scalar property writes; finished-tween removal is a sparse decision. |

**Dual implementations:** the CPU `blendMorphPositions / blendMorphNormals` and the GPU vertex-shader morph blend in `assets/shaders/scene.vert` are paired CPU spec / GPU runtime; the parity test is `tests/test_morph_target_pipeline.cpp` (the math equivalence of the spec is also pinned by `tests/test_morph_target.cpp`). Skeletal skinning has no CPU mirror in `engine/animation` — the CPU side stops at `getBoneMatrices()`; the vertex shader does the per-vertex multiply.

## 7. Threading model

| Caller thread | Allowed APIs | Locks held |
|---------------|--------------|------------|
| **Main thread** | All of `engine/animation`. `Scene::update` walks the component tree on the main thread, calling `Component::update(dt)` on each `SkeletonAnimator` / `TweenManager` / `SpriteAnimation`. In the editor's Edit mode it calls `updateInEditor(dt)`, which holds a `SkeletonAnimator` in its pose. An `IKComponent` bends that held pose each frame, so its target, weight and pole vector can be set by eye. State machines and IK solvers are also main-thread. | None — no internal locks. |
| **Worker threads** | `MotionDatabase::build`, submitted by `MotionDatabaseCache`. It reads only the shared `Skeleton` and `AnimationClip`s, and writes a database no one reads until its atomic `built` flag is set. | None |

**Main-thread-only by contract**, apart from that build. Animation has no `std::shared_ptr` race because per-instance buffers (`m_local*`, `m_boneMatrices`, `m_morphWeights`) are never read on a thread other than the one running `update`. The shared `Skeleton` and `AnimationClip` are read-only after asset load.

**Worker-thread sampling — flagged but not implemented.** Per-character pose evaluation (steps 1–5 of §5's per-frame flow, ending at `m_boneMatrices`) is embarrassingly parallel across animators (no cross-instance state). A future job-system migration could move every animator's pose evaluation to a worker pool fan-out and join before the renderer's bone-matrix upload. Tracked as Open Q3 in §15 — the public API does not promise thread-safety today and downstream callers must not assume it.

## 8. Performance budget

60 FPS hard requirement → 16.6 ms/frame. `engine/animation` is per-character work; the budget scales with the number of animated entities in scene. Architectural-walkthrough scenes (the engine's primary use case) typically have 0–4 animated characters; broader-game scenes may have dozens.

Not yet measured — will be filled by the Phase 11 audit (concretely, end of Phase 10.9 cycle); tracked as Open Q5 in §15.

Tentative target shape (will replace once measured):

- `SkeletonAnimator::update` per character (≤ 64 joints, single-clip): target < 0.05 ms.
- `SkeletonAnimator::update` per character (crossfade): target < 0.10 ms.
- `AnimationStateMachine::update` per character: target < 0.01 ms.
- `Tween::update`: target < 0.001 ms each; manager hot path budget < 0.1 ms total.
- `SpriteAnimation::tick`: target < 0.005 ms each.
- Motion matching search: 50 µs in 99 of 100 searches at 24,000 frames (`MotionMatchingBenchmark` prints the reading in a Release build).
- IK solver call (one of two-bone / look-at / foot): target < 0.01 ms each.

**Profiler markers / capture points:** `engine/animation` does not currently emit `glPushDebugGroup` markers (no GPU work in this subsystem). The relevant downstream site is the renderer's bone-matrix-upload pass at `engine/renderer/renderer.cpp:1500-1510`, but **no `glPushDebugGroup` is emitted there today** — this matches the renderer spec's §15 Q2 "GPU debug markers not yet wired" debt. When that debt closes, the proposed marker name for this site is `scene_pass_skinned_upload`. For CPU-side capture under Tracy / `PerformanceProfiler`, the registry-level `SystemMetrics` table catches the time spent inside each system's `update` — animation work currently rolls up under `Scene` (component-tree update) rather than a dedicated system, which is part of why §15-Q4 calls for a wrapper system.

## 9. Memory

| Aspect | Value |
|--------|-------|
| Allocation pattern | Heap. `std::vector` for pose buffers, channels, weights; `std::shared_ptr` for skeletons + clips (shared across instances); `std::unordered_map` in state machine + sprite animation. No arena, no per-frame transient allocator. |
| Per-instance peak | A single `SkeletonAnimator` with 64 joints: ~16 KB pose buffers (T/R/S × prev + current + global + bone-matrices). Doubled during crossfade. Morph weights bounded by `Mesh::MAX_MORPH_TARGETS` × 4 bytes for each mesh with blend shapes. |
| Shared peak | `Skeleton` ~10 KB (128 joints × ~80 bytes); `AnimationClip` size dominated by keyframe data — typical humanoid clip ~50 KB–1 MB depending on duration and channel density. Morph data scales with vertex count × target count: a 5k-vert head with 8 targets ≈ 480 KB of position deltas alone. |
| Ownership | `Skeleton` + `AnimationClip` + `MorphTargetData` owned by `Model` in `engine/resource`; `SkeletonAnimator` holds `shared_ptr` references. `Tween` / `TweenManager` / `SpriteAnimation` own their internal state outright. |
| Lifetimes | Asset-resident: scene-load lifetime (until model unloaded). Per-instance: entity lifetime. Reusable pose buffers retain capacity across frames once `setSkeleton` has resized them — no re-alloc on the hot path. |

`std::vector::resize` happens at `setSkeleton` time and at the lazy growth in WEIGHTS-channel sampling; both are init-path allocations. `clone()` allocates fresh per-instance buffers via `initializeBuffers()` (one-time cost).

## 10. Error handling

Per CODING_STANDARDS §11. No exceptions in steady-state.

| Failure mode | Reported as | Caller's recourse |
|--------------|-------------|-------------------|
| `SkeletonAnimator::update` with no active clip | Silent no-op; `m_rootMotionDelta*` cleared | Caller must `play(...)` first. Without a skeleton a clip moves blend shapes only. |
| `play(name)` with unknown clip name | Silent (loop falls through; `m_activeClipIndex` unchanged) | Caller checks `getActiveClipIndex()` to confirm; an optional `bool play(...)` return is on the open list (Q2). |
| `playIndex(out-of-range)` / `getClip(out-of-range)` | Silent (early return) / null `shared_ptr` | Caller validates against `getClipCount()`. |
| Joint index out of skeleton range in a channel | Channel skipped during sampling | Asset-level error; `gltf_loader` should have caught it. |
| Zero-duration clip | Sampled at time 0, as a still pose | None needed. |
| Empty channel timestamps / values | `sampleVec3` returns zero, `sampleQuat` returns identity | Authoring error; surfaces as "T-pose for that bone". |
| Asset version drift (glTF schema bumps) | Caught at `gltf_loader` (out of scope here) | Loader returns failure; engine substitutes a placeholder model. |
| Mismatched bone count between clip's joint indices and the bound skeleton | Channels with `jointIndex >= jointCount` skipped | Author retargets the clip; runtime keeps running with bind pose for affected bones. |
| `Skeleton::buildUpdateOrder` finds an orphan / cycle | Orphan appended at tail in storage order; debug `assert` on parent-precedes-child invariant | Author fixes the skeleton; release build muddles through. |
| `IK::solveTwoBoneIK` target unreachable | `result.reached = false`; arm extends fully toward target | Caller checks `reached`; foot IK exposes `pelvisOffset` as the standard "lower the body to compensate" path. |
| `Tween` advanced after `stop()` | No-op (`m_finished` flag short-circuits) | None needed. |
| `TweenManager::add` causing internal vector reallocation | Returned reference dangles | Caller chains config calls in one expression; documented in §4 contract. |
| `SpriteAnimation::play` on a clip with zero frames | Silent no-op | Authoring error. |
| OOM during pose-buffer resize | `std::bad_alloc` propagates | App aborts (CODING_STANDARDS §11). |

`Result<T,E>` / `std::expected` not yet used here — the subsystem predates the codebase-wide policy. Migration tracked as Open Q6.

## 11. Testing

| Concern | Test file | Coverage |
|---------|-----------|----------|
| Sampler interpolation (STEP / LINEAR / CUBICSPLINE; quaternion double-cover audit A2) | `tests/test_animation_sampler.cpp` | Public API contract + audit regression |
| Generic curve evaluation | `tests/test_animation_curve.cpp` | Public API contract |
| State machine transitions, triggers, exit-time | `tests/test_animation_state_machine.cpp` | Public API contract |
| Skeleton joint hierarchy + DFS update order (audit A1) | `tests/test_skeleton.cpp` | Public API contract + audit regression |
| `SkeletonAnimator` playback, crossfade, bone-matrix correctness, shuffled-vs-sorted equivalence | `tests/test_skeleton_animator.cpp` | Public API contract + audit regression |
| Saving and loading an animated `.glb`, Play then Stop, holding still in Edit mode | `tests/test_animated_model_save.cpp` | 3D_E-1425 |
| Root motion delta extraction | `tests/test_root_motion.cpp` | Public API contract |
| Motion matching: features, search, transitions, loops, mirroring, prediction; clip events; the search benchmark | `tests/test_motion_matching.cpp` | Public API contract + regression |
| Motion matching, clip events and footsteps run through the engine; the glTF event reader | `tests/test_motion_matching_system.cpp` | Integration |
| IK solvers (two-bone reach + pole vector A4, look-at clamp, foot IK + pelvis offset) | `tests/test_ik_solver.cpp` | Public API contract + audit regression |
| Morph target CPU blend (positions + normals) | `tests/test_morph_target.cpp` | Public API contract |
| Morph target GPU pipeline parity (CPU spec ↔ GPU vert shader) | `tests/test_morph_target_pipeline.cpp` | Cross-subsystem CPU/GPU parity |
| Easing curves (Penner + cubic bezier) | `tests/test_easing.cpp` | Public API contract |
| `Tween` + `TweenManager` (factory, easing, events, loop / ping-pong, cancel-by-target) | `tests/test_tween.cpp` | Public API contract |
| `TweenManager` in the engine: script nodes, saving, Play mode, removal mid-tween | `tests/test_tween_wiring.cpp` | Integration |
| `SpriteAnimation` (forward / reverse / ping-pong, frame timing, `advancedLastTick`) | `tests/test_sprite_animation.cpp` | Public API contract |
| Motion-vector overlay's `prevWorldMatrix` for skinned objects | `tests/test_motion_overlay_prev_world.cpp` | Cross-subsystem regression |

**Adding a test for `engine/animation`:** drop a new `tests/test_<thing>.cpp` next to its peers; link against `vestige_engine` + `gtest_main` in `tests/CMakeLists.txt` (auto-discovered via `gtest_discover_tests`). Use the public types directly without an `Engine` instance — every primitive in this subsystem is unit-testable headlessly. Hand-built skeletons must call `buildUpdateOrder()` after populating joints. Deterministic seeding for randomness via fixed seeds inline (no engine-wide random helper currently consumed by these tests).

**Coverage gap:** the CPU side is well-covered; the GPU side (the vertex-shader skinning + morph blend) is exercised via the visual-test runner (`engine/testing/visual_test_runner.h`) and the morph-target pipeline integration test, not headless unit tests. There is no headless unit test that verifies `getBoneMatrices()` upload survives the SSBO round-trip — that surfaces only at visual smoke time.

## 12. Accessibility

`engine/animation` produces no user-facing pixels or sound directly, but it gates several photosensitive / reduced-motion concerns downstream:

- **Reduced motion (`Settings::accessibility.reducedMotion`)** — when enabled, downstream consumers should reduce or disable camera-shake, screen-flash, and exaggerated tween-driven UI motion. The setting flows through `engine/core` apply-sinks; `engine/animation` itself reads no settings, but `Tween` / `TweenManager` are the most common animation-of-UI primitive and any UI built atop them must respect the flag (consume via the renderer accessibility sink, gate the `mgr.add(t)` call). `SkeletonAnimator` playback speed is rebindable via `setSpeed` if a future "slow down characters" toggle is added.
- **Photosensitive caps (`PhotosensitiveSafetyWire`)** — flash and strobe limits live in `engine/accessibility/photosensitive_safety.h`. `Tween` event callbacks driving full-screen flashes must run through the photosensitive store, not write the screen directly.
- **Captions / subtitles** — a spoken clip needs a caption in `assets/captions.json`: that is the primary channel, and lip sync a supplement to it.

`engine/animation` itself has no input, no UI rendering, and no audio.

## 13. Dependencies

| Dependency | Type | Why |
|------------|------|-----|
| `engine/scene/component.h`, `entity.h` | engine subsystem | `SkeletonAnimator` and `TweenManager` are `Component` subclasses; a component finds its neighbours through its entity. |
| `engine/core/logger.h`, `job_system.h` | engine subsystem | Warnings; the motion database is built on a worker. |
| `engine/audio/audio_spectrum.h` | engine subsystem | Loudness-driven lip sync. |
| `engine/utils/spsc_ring.h`, `path_sandbox.h`, `json_number.h` | engine subsystem | Lip sync tracks: hand-over between threads, safe paths, checked numbers. |
| `<glm/glm.hpp>`, `<glm/gtc/quaternion.hpp>` | external | Math primitives — `vec3`, `mat4`, `quat`, `slerp`, `mix`. |
| `<cmath>`, `<algorithm>`, `<vector>`, `<unordered_map>`, `<memory>`, `<string>`, `<functional>`, `<cstdint>` | std | Standard library — public-header includes (the `<cstring>` / `<cassert>` uses are `.cpp`-only and not part of the public API surface). |

**Direction:** `engine/animation` is depended on by `engine/scene` (component update tree), `engine/renderer/mesh` (morph data + bone matrices), `engine/utils/gltf_loader` (asset construction), `engine/resource/model` (asset bundle), `engine/editor/panels/model_viewer_panel` (preview UI) and `engine/systems` (drives the components). `engine/animation` does **not** depend on `engine/renderer`, `engine/physics` or `engine/systems`, nor on `Engine`, so it can be tested without a window. From `engine/audio` it uses only the spectrum maths, not the audio engine.

## 14. References

External / current (≤ 1 year old where possible):

- Daniel Holden. *Inertialization* (2024–2025, ongoing series) — canonical write-up of inertialization-as-blend-replacement; pole-vector / forward-kinematics conventions used in the IK audit. <https://theorangeduck.com/page/inertialization>
- Saeed Ghorbani. *Interactive Inverse Kinematics: CCD, FABRIK, and Jacobian Transpose* (2025). Comparison of analytical vs. iterative chain solvers; informs the choice to ship analytic two-bone first. <https://saeed1262.github.io/blog/2025/inverse-kinematics-models/>
- Andreas Aristidou et al. *FABRIK: A fast, iterative solver for the Inverse Kinematics problem.* — reference for any future N-bone chain support. <https://andreasaristidou.com/FABRIK>
- Epic Games. *Game Animation Sample Project — UE 5.7 updates* (2025). Current best-practice motion-matching + chooser pattern. <https://www.unrealengine.com/tech-blog/explore-the-updates-to-the-game-animation-sample-project-in-ue-5-7>
- Khronos Group. *glTF 2.0 specification — Animation and Skinning* (DeepWiki summary, 2025). Authoritative interpolation modes (STEP / LINEAR / CUBICSPLINE), JOINTS_n / WEIGHTS_n attributes, inverse-bind matrices. <https://deepwiki.com/facebook/glTF/2.5-animation-and-skinning>
- KhronosGroup. *glTF Tutorials — Simple Skin* (current). Used in cross-checking `loadSkin` semantics. <https://github.com/KhronosGroup/glTF-Tutorials/blob/main/gltfTutorial/gltfTutorial_019_SimpleSkin.md>
- Guillaume Blanc. *ozz-animation — open-source C++ skeletal animation library and toolset* (2025). Reference architecture for runtime sampling + blending; the engine deliberately ships a smaller surface than ozz but the conceptual split (skeleton ↔ clip ↔ sampler ↔ animator) matches.  <https://guillaumeblanc.github.io/ozz-animation/>
- David Bizzocchi (Bungie). *Inertialization: High-Performance Animation Transitions in Gears of War.* GDC. — origin of the technique; `inertialization.{h,cpp}` is a port. <https://www.youtube.com/watch?v=BYyv4KTegJI>
- Daniel Holden. *Dead Blending* (2025) — natural successor / alternative framing for blending; informs §15 thinking about the next blend implementation. <https://theorangeduck.com/page/dead-blending>
- Robert Penner. *Easing Equations* (canonical, embedded into `easing.cpp`).
- W3C / CSS Working Group. *cubic-bezier(x1, y1, x2, y2)* — the four-control-point form `CubicBezierEase` matches.

Internal cross-references:

- `CODING_STANDARDS.md` §11 (errors), §12 (memory), §17 (CPU/GPU), §18 (public API), §27 (units).
- `ARCHITECTURE.md` (subsystem map; component update flow).
- `ROADMAP.md` Phase 7 (foundation), Phase 10.9 Slice 6 (A1–A5 audit fixes), Phase 10.9 Slice 8 W12 (zombie relocation).
- `docs/phases/phase_07a_design.md`, `phase_07b_design.md`, `phase_07c_design.md`, `phase_07d_design.md` — original design.

## 15. Open questions

| # | Question | Owner | Target |
|---|----------|-------|--------|
| 1 | Multi-track blend tree / additive layer support — current animator does single-clip + single crossfade. Layered IK on animation, additive run-on-top-of-walk, and partial-body masks are unimplemented. | `milnet01` | post-MIT release (Phase 12) |
| 2 | `SkeletonAnimator::play(name)` returns void — caller can't tell whether the name resolved. Either return `bool`, log a warning on miss, or both. | `milnet01` | Phase 11 entry |
| 3 | Worker-thread sampling — pose evaluation across animators is embarrassingly parallel; no current `update` is dispatched off-main-thread. Decide whether to job-system fan-out or document main-thread-only normatively. | `milnet01` | Phase 11 entry (decision) / post-MIT (impl) |
| 4 | No dedicated `AnimationSystem` (`ISystem`) — the per-frame work rolls up under `Scene`'s component update. A wrapper would surface metrics in the `SystemRegistry` table and pair naturally with `CharacterSystem`'s "owns animation" comment in `engine/systems/character_system.h:21`. | `milnet01` | Phase 11 entry |
| 5 | §8 performance numbers are placeholders. Need a Tracy capture across the standard demo + a populated-NPC scene. | `milnet01` | Phase 11 audit (concrete: end of Phase 10.9 cycle) |
| 6 | No `Result<T, E>` / `std::expected` adoption — silent no-ops on bad inputs predate the codebase-wide policy. Migration on the broader engine debt list. | `milnet01` | post-MIT release (Phase 12) |
| 7 | A motion-matched character does not collide with walls: it has no character controller. | `milnet01` | triage (depends on biblical-game phase scoping) |
| 8 | `SkeletonAnimator` exposes pose-buffer member access (`m_clips`, `m_localTranslations`) as public for the loader's convenience. Migrating the loader to a friend or a builder would re-encapsulate. | `milnet01` | post-MIT release (Phase 12) |
| 9 | Root motion `APPLY_TO_TRANSFORM` mode — the delta is computed and exposed, but no built-in path applies it to the entity. Currently the caller is responsible; documenting that explicitly OR shipping a default applier is open. | `milnet01` | Phase 11 entry |
| 10 | No CCD or FABRIK chain solver — analytic two-bone is sufficient for arms / legs. A general N-bone solver (tails, spines, finger chains) is out of scope for v0.x; FABRIK is the recommended starting point per §14 references. | `milnet01` | post-MIT release (Phase 12) |

## 16. Spec change log

| Date | Spec version | Author | Change |
|------|--------------|--------|--------|
| 2026-04-28 | 1.0 | milnet01 | Initial spec — `engine/animation` foundation since Phase 7, post Phase 10.9 Slice 6 audit fixes (A1 / A2 / A4 / A5) and Slice 8 W12 zombie relocation. |
