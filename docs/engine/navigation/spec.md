# Subsystem Specification — `engine/navigation`

## Header

| Field | Value |
|-------|-------|
| Subsystem | `engine/navigation` |
| Status | `shipped` |
| Spec version | `1.2` |
| Last reviewed | `2026-04-28` (initial draft — pending cold-eyes review) |
| Owners | `milnet01` |
| Engine version range | `v0.1.x` (Recast/Detour pipeline added pre-Phase 10) |

---

## 1. Purpose

`engine/navigation` is the navigation-mesh (navmesh) layer: it bakes a walkable surface from scene triangle geometry, then answers "find me a path from A to B" / "snap this point to walkable ground" / "is this point on the navmesh" queries against that surface. It exists as a separate subsystem because the cost split is dramatic — bake is heavyweight, editor-time, one-shot; query is lightweight, per-frame, hot-path — and because Recast/Detour (the upstream library) draws the same line. For the engine's primary use case — first-person walkthroughs of biblical structures (Tabernacle, Solomon's Temple) — `engine/navigation` is what lets a guide-NPC, a roaming priest, or an interactive tour-companion follow a believable route through architecture authored in the editor. It is **not** the player's collision-resolution path (that's `engine/core/first_person_controller.h` + `engine/physics/`); it is the path NPCs and AI agents reason about.

## 2. Scope

| In scope | Out of scope |
|----------|--------------|
| `NavMeshBuilder` — Recast voxelisation pipeline (heightfield → compact heightfield → contours → poly mesh → detail mesh → Detour data) | Triangle source: vertex/index buffers come from `engine/scene/` `MeshRenderer` components |
| `NavMeshQuery` — A* polygon search, string-pulled waypoint extraction, nearest-poly snap, on-mesh test | Animating the walkers — `engine/animation` (motion matching); joining the two — `CrowdSystem` (`engine/systems/`) |
| `NavMeshBuildConfig` — agent radius / height / max-climb / slope, voxel cell size, region thresholds | Tile cache, dynamic obstacles (`dtTileCache`) — not wrapped (Open Q2) |
| `NavCrowd` — path-following and avoidance over Recast's `DetourCrowd`: walkers go to goals round each other and round obstacles that move | Flocking, formations, right of way in a doorway |
| `NavAgentComponent` — where a character is sent, its rounds, size and speed (data only) | Reading and writing it in scenes — `NavAgent` in `engine/utils/physics_animation_serializers.cpp` |
| `PathResult` + `findPathWithStatus` — surfaces Detour's `DT_PARTIAL_RESULT` flag for AI re-plan logic | Off-mesh connections (`dtOffMeshConnection`) — schema absent; pipeline-ready but unused (Open Q4) |
| Polygon-edge extraction for debug overlay (`extractPolygonEdges`) | Editor UI (the navmesh panel) — `engine/editor/panels/navigation_panel.h` |
| `NavMeshBakeJob` — one bake on a `JobSystem` worker | Persisting the baked navmesh to disk — baked again on every editor request (Open Q5) |
| `NavigationSystem` (in `engine/systems/`) — `ISystem` host that owns the builder, the query and the bake job, and publishes `NavMeshBakedEvent` | — |

## 3. Architecture

```
                     ┌──────────────────────────┐
                     │   NavigationSystem       │  (engine/systems/navigation_system.h:23)
                     │   ISystem; bake API +    │
                     │   query forward          │
                     └─────┬──────────────┬─────┘
                           │ owns         │ owns
                           ▼              ▼
                ┌────────────────┐  ┌─────────────────┐
                │ NavMeshBuilder │  │ NavMeshQuery    │
                │ (Recast wrap)  │  │ (Detour wrap)   │
                └───────┬────────┘  └────────┬────────┘
                        │ produces           │ reads
                        ▼                    ▼
                ┌─────────────────────────────────────┐
                │  dtNavMesh*  (Detour binary blob)   │
                │  owned by NavMeshBuilder            │
                └─────────────────────────────────────┘
                        ▲                    ▲
                        │ scene geometry      │ start / end
                        │ (vbo + ebo readback)│
                        │                    │
                ┌───────┴────────┐  ┌────────┴────────┐
                │  Scene +       │  │  AI / scripted  │
                │  MeshRenderer  │  │  consumer       │
                └────────────────┘  └─────────────────┘

Per-entity:  NavAgentComponent (radius, height, speed, goal, rounds)
             → CrowdSystem (engine/systems/) → NavCrowd (Detour's dtCrowd, over the
             same dtNavMesh) → MotionMatchingComponent::carry, which moves the entity.
```

Key abstractions:

| Abstraction | Type | Purpose |
|-------------|------|---------|
| `NavMeshBuilder` | class (RAII; non-copyable) | Bakes a Detour navmesh from scene geometry via the standard Recast pipeline (rasterise → filter → compact → erode → distance-field → regions → contours → poly mesh → detail mesh). `engine/navigation/nav_mesh_builder.h:28` |
| `NavMeshGeometry`, `collectNavMeshGeometry` | struct + function | A copy of the scene's meshes, each read back once however many entities share it. `engine/navigation/nav_mesh_builder.h` |
| `buildNavMesh` | function | The Recast build from that copy, on any thread, with progress and cancel (`NavMeshBuildProgress`). `engine/navigation/nav_mesh_builder.h` |
| `NavMeshBakeJob` | class | One such build on a `JobSystem` worker. `engine/navigation/nav_mesh_bake_job.h` |
| `NavMeshBuildConfig` | struct (POD) | All knobs for a bake (cell size, agent dims, region thresholds, simplification). `engine/navigation/nav_mesh_config.h:15` |
| `NavMeshQuery` | class (RAII; non-copyable) | A\* path search + snap + on-mesh test against a built navmesh. `engine/navigation/nav_mesh_query.h:60` |
| `PathResult` | struct | `waypoints` + `partial` flag — distinguishes "arrived" from "best-guess stop short of unreachable target." `engine/navigation/nav_mesh_query.h:26` |
| `detail::isPartialPathStatus` | free function | Whether a `dtStatus` says the path stops short (`DT_PARTIAL_RESULT` or `DT_BUFFER_TOO_SMALL`) — exposed for testability without a live navmesh. `engine/navigation/nav_mesh_query.h:52` |
| `NavAgentComponent` | `Component` (data) | Where a character is sent, its rounds, size and speed; `CrowdSystem` walks it there. `engine/navigation/nav_agent_component.h` |
| `NavCrowd` | class (non-copyable) | Points with a radius that walk to goals over a navmesh and step round each other. Knows no scenes or entities. `engine/navigation/nav_crowd.h` |
| `NavigationSystem` | `ISystem` | Engine-side host: lifetime, bake API, `NavMeshBakedEvent` publish, runtime query forward. `engine/systems/navigation_system.h:23` |
| `NavMeshBakedEvent` | event struct | Published on successful bake (poly count + ms). Defined in `engine/core/system_events.h`. |

## 4. Public API

Small surface — the headers downstream code may include:

```cpp
// engine/navigation/nav_mesh_config.h
struct NavMeshBuildConfig
{
    float cellSize           = 0.3f;   // voxel XZ size, metres
    float cellHeight         = 0.2f;   // voxel Y size, metres
    float agentHeight        = 1.8f;   // human-scale default
    float agentRadius        = 0.4f;
    float agentMaxClimb      = 0.4f;   // max step-up the agent can climb
    float agentMaxSlope      = 45.0f;  // walkable-surface cutoff, degrees
    float regionMinSize      = 8.0f;
    float regionMergeSize    = 20.0f;
    float edgeMaxLen         = 12.0f;
    float edgeMaxError       = 1.3f;
    int   vertsPerPoly       = 6;      // Detour caps at 6
    float detailSampleDist   = 6.0f;
    float detailSampleMaxError = 1.0f;
};
```

```cpp
// engine/navigation/nav_mesh_builder.h
class NavMeshBuilder
{
    bool      buildFromScene(Scene& scene, const NavMeshBuildConfig& = {});  // editor-time, blocking
    bool      install(NavMeshBuildResult);                                    // takes over a finished build
    void      clear();                                                        // frees dtNavMesh
    bool      hasMesh() const;
    dtNavMesh* getNavMesh();                                                  // borrowed pointer; owned by builder
    int       getPolyCount()      const;
    float     getLastBuildTimeMs() const;
    void      extractPolygonEdges(std::vector<glm::vec3>& out, float yLift = 0.0f) const;  // GL_LINES segments
};
```

```cpp
// engine/navigation/nav_mesh_query.h
enum class PathGap { NONE, NO_WAY, TOO_LONG, GAVE_UP };   // why a path stops short
struct PathResult { std::vector<glm::vec3> waypoints; bool partial = false; PathGap gap = PathGap::NONE; };

class NavMeshQuery
{
    bool        initialize(dtNavMesh*);          // borrows, does not take ownership
    void        shutdown();
    bool        isReady() const;
    PathResult  findPathWithStatus(const glm::vec3& start, const glm::vec3& end, int mostPolygons = MAX_PATH_POLYS);
    std::vector<glm::vec3> findPath(const glm::vec3& start, const glm::vec3& end);  // legacy — drops partial flag
    glm::vec3   findNearestPoint(const glm::vec3& point);                // snap to navmesh; returns input if off-mesh
    bool        isPointOnNavMesh(const glm::vec3& point);
};
namespace detail { bool isPartialPathStatus(unsigned int dtStatus); PathGap pathGapOf(unsigned int dtStatus); }  // exposed for unit tests
```

```cpp
// engine/navigation/nav_agent_component.h
class NavAgentComponent : public Component
{
    float     radius           = 0.4f;
    float     height           = 1.8f;
    float     maxSpeed         = 3.5f;       // m/s
    float     maxAcceleration  = 8.0f;       // m/s^2
    std::vector<glm::vec3> rounds;           // goes to these in turn, for ever
    float     restSeconds      = 0.0f;       // at each of them
    NavWalkState state;                      // written by CrowdSystem: STANDING, WALKING, ARRIVED, NO_WAY, TOO_FAR
    void      walkTo(const glm::vec3& goal);
    void      stop();
    std::unique_ptr<Component> clone() const override;   // without the goal
};
```

```cpp
// engine/navigation/nav_crowd.h
class NavCrowd
{
    bool initialize(dtNavMesh*, int capacity);           // borrows the navmesh
    int  addWalker(const glm::vec3&, const NavWalkerBody&);
    int  addObstacle(const glm::vec3&, float radius, float height);   // such as the player
    void remove(int id);
    void walkTo(int walker, const glm::vec3& goal);      // getState() tells whether a way was found
    void stop(int walker);
    void place(int walker, const glm::vec3&);            // where it really is, before each update
    void setHeld(int walker, bool isHeld);               // something else keeps it from walking
    void moveObstacle(int obstacle, const glm::vec3& position, const glm::vec3& velocity);
    void update(float deltaTime);
    glm::vec3 getPosition(int id) const;  glm::vec3 getVelocity(int id) const;
    NavWalkState getState(int walker) const;
};
```

```cpp
// engine/systems/navigation_system.h — ISystem facade (lives in engine/systems/, listed here because it is the
// canonical entry point for downstream code that wants to bake / query / observe).
class NavigationSystem : public ISystem
{
    bool       startBakeNavMesh(Scene&, const NavMeshBuildConfig& = {});  // on a worker; update() installs the result
    bool       isBakingNavMesh() const;  int bakeStepsDone() const;
    void       cancelBakeNavMesh();      bool hasBakeFailed() const;
    bool       bakeNavMesh(Scene&, const NavMeshBuildConfig& = {});   // the same, waiting for it
    bool       hasNavMesh()    const;
    void       clearNavMesh();
    NavMeshBuilder& getBuilder();
    NavMeshQuery&   getQuery();
    std::vector<glm::vec3> findPath(const glm::vec3& start, const glm::vec3& end);
    glm::vec3       findNearestPoint(const glm::vec3& point);
};
```

**Non-obvious contract details:**

- **A bake has two halves.** `collectNavMeshGeometry` reads the meshes back from OpenGL (GL), so it runs on the main thread; it leaves the GL bindings as they were. `buildNavMesh` works on that copy alone, so any thread may run it. `NavMeshBuilder::buildFromScene` runs both and waits; `NavigationSystem::startBakeNavMesh` runs the second on a worker.
- `NavMeshBuilder::getNavMesh()` returns a **borrowed** `dtNavMesh*`. Lifetime is tied to the builder; `clear()` frees it. Callers (`NavMeshQuery::initialize`) must not call `dtFreeNavMesh` on it.
- `NavMeshQuery::initialize` borrows the navmesh — it does not extend lifetime. If the builder is cleared or takes over another build, the query goes invalid; `NavigationSystem` shuts it down before a clear and points it at the new navmesh after a bake.
- `NavMeshQuery::findPath` is the **legacy** overload — it discards the partial-result flag for back-compat with pre-Slice-3-S8 call sites. New code calls `findPathWithStatus` and branches on `PathResult::partial`.
- `findNearestPoint` returns the **input point unchanged** when the point is not within the search extents (`{2.0, 4.0, 2.0}` m half-extents). Callers that need to distinguish "snapped" from "off-mesh" must call `isPointOnNavMesh` first.
- `extractPolygonEdges` skips off-mesh connections (`DT_POLYTYPE_OFFMESH_CONNECTION`) — those are 2-vertex links between disjoint patches and would draw misleading line segments in a polygon-outline overlay.
- Vertex ingestion assumes the engine's standard vertex layout: position vec3, normal vec3, texCoords vec2, tangent vec3, bitangent vec3 = 14 floats / 56 bytes / position at offset 0. The bake takes the stride and position offset from `sizeof(Vertex)` and `offsetof` (`nav_mesh_builder.cpp`).
- `collectNavMeshGeometry` leaves out what has a `NavAgentComponent` or a `MotionMatchingComponent`, and all below it, so what a character wears goes too: a character walks about, and baked in it would stand in a hole of its own. A skinned mesh without either is a building.
- `NavCrowd::walkTo` only notes the goal. Each `update` looks up at most `WAYS_PER_UPDATE` ways, in turn, and those who wait stand; many sent out at once do not hold up a frame.
- A goal no path leads to is refused (`NO_WAY`); Detour's crowd alone would walk to the nearest place it can reach. A way over many polygons is walked in parts, as Detour's crowd holds fewer than 256: when few polygons of one part are left the next is looked up. Where the search runs out of nodes, it is not known whether a way exists: the walker stands (`TOO_FAR`), and the first time a crowd meets this the log says so.
- A walker held up near its goal counts as arrived, so people sent to one spot gather round it. Near is measured along the way that is left, so a goal behind a wall or on another floor is not near. That is about people in the way: one that lies on the ground or is paused is told apart by `setHeld`, and keeps its goal until it can walk.
- Keeping out of each other's way can end with nobody moving: two face each other in a doorway, or one stands before a row of people who have arrived. So a walker that hardly gets on for a while pushes: it goes straight on, slower, and those it touches are moved aside. While anybody pushes, `update` takes shorter steps, which keeps bodies from being pressed into each other; it never takes more of them than the longest update without a crush, so a slow frame does not make the next one slower. Below about 22 frames a second bodies are therefore pressed further. Only one pushes at a time in any one place, because two who push each other can both be stuck, and one that gets nowhere by pushing leaves the turn to another.
- `CrowdSystem` walks at most `MAX_WALKERS` characters; the player has a place of its own besides. The rest stand still, and the log says so.
- A scene keeps a character's radius, height, speed, acceleration, rounds and rest, not where `walkTo` sent it: that belongs to the Play that did so. Values outside `NavWalkerBody`'s limits, or `NavAgentComponent`'s, are limited on loading, and a place that is not three numbers is left out, both with a warning. A value set in code is limited when the crowd takes it.
- An obstacle is a crowd agent marked as off the navmesh: Detour neither steers nor moves it, but the walkers still avoid it.
- A path keeps clear of walls by the radius the navmesh was baked for (`NavMeshBuildConfig::agentRadius`), not by `NavAgentComponent::radius`, which only keeps people apart.

**Stability:** the four public headers above are semver-frozen for `v0.x`. The legacy `findPath` overload (no status) will be retained — callers that need to migrate add the new overload alongside.

## 5. Data Flow

**Bake (editor-time, on user request — `NavigationSystem::startBakeNavMesh`):**

1. `NavigationPanel` → `NavigationSystem::startBakeNavMesh(scene, config)`. While a bake runs a second is refused; the panel shows its progress and a cancel button.
2. `collectNavMeshGeometry` walks every `Entity` with a `MeshRenderer` on the main thread, reads each distinct mesh back once, and notes where each entity stands. With no geometry the bake fails here.
3. `NavMeshBakeJob` hands the copy to a worker. `buildNavMesh` puts the positions in world space.
4. Settings and scene size checked (§ 10) → AABB derived → `rcConfig` populated from `NavMeshBuildConfig`.
5. **Recast pipeline (10 steps):** create heightfield → mark walkable triangles by slope → rasterise → filter low-hanging obstacles + ledges + low-height spans → build compact heightfield → erode by agent radius → distance field → regions → contours → poly mesh → detail mesh.
6. **Detour build:** flag every poly walkable (flags=1), `dtCreateNavMeshData` packs the binary blob, `dtAllocNavMesh` + `dtNavMesh::init(... DT_TILE_FREE_DATA)` takes ownership of the blob.
7. The Recast intermediates are freed. A cancelled build stops after its running step and gives nothing.
8. `NavigationSystem::update` collects the result on the main thread, installs it in the builder in place of the navmesh in use, and points `NavMeshQuery` at it (2048 is the most search nodes for A\*). The navmesh in use stays when the bake fails.
   Leaving the scene cancels the bake and clears the navmesh baked from it. Leaving Play does neither: it puts the same scene back. Shutdown cancels the bake without waiting.
9. `EventBus::publish(NavMeshBakedEvent{polyCount, buildTimeMs})` — editor UI / debug overlay observes.

**Query (steady-state, can be per-frame — `NavMeshQuery::findPathWithStatus`):**

1. Caller passes world-space `start` / `end`.
2. `findNearestPoly` snaps both endpoints to navmesh poly refs using a fixed `{2, 4, 2}` m search box.
3. If either snap fails, return empty `PathResult` (no path).
4. `findPath` runs Detour A\* over polygon refs, capped at 256 polys (`MAX_PATH_POLYS`), or at fewer when the caller says so.
5. `isPartialPathStatus` → `PathResult::partial`: no way to the end was found, or the way is longer than step 4 can hold. `PathResult::gap` says which.
6. `findStraightPath` string-pulls the polygon corridor into world-space waypoints.
7. Caller branches on `partial` — re-plan, notify, or proceed.

**Walking (per frame, while the scene plays — `CrowdSystem::update`):**

1. Tell the `NavCrowd` where each character with a `NavAgentComponent` and a `MotionMatchingComponent` stands, and where the player stands.
2. Pass on new goals; send those whose rest is over to the next of their rounds.
3. `NavCrowd::update` looks up ways, follows them and avoids collisions.
4. `MotionMatchingComponent::carry` gets each character's step. `MotionMatchingSystem` runs next: it moves the entity by exactly that and picks clips for it, so the feet match the ground covered.

A new bake, a cleared navmesh or the end of Play starts the crowd afresh.

**Exception path:** every Recast / Detour step that fails logs `Logger::error(...)` and gives no navmesh; intermediates are freed in reverse order. Query failures (no path, off-mesh endpoints, uninitialised query) return empty `PathResult`. No exceptions cross the subsystem boundary.

## 6. CPU / GPU placement

Per CLAUDE.md Rule 7. **Pure CPU subsystem** — Recast/Detour is a CPU-only library by design and the engine does not stage any GPU compute fallback.

| Workload | Placement | Reason |
|----------|-----------|--------|
| Recast voxel build, region build, contour + poly + detail mesh | CPU (`JobSystem` worker; the calling thread for `buildFromScene`) | Recast is a CPU-only library; the algorithm is sparse + branch-heavy, not data-parallel-friendly. Per CODING_STANDARDS §17 heuristic: branching / sparse / decision → CPU. |
| Geometry collection from scene (`glGetBufferSubData` readback) | CPU (main thread, GL-context-bound) | GL readback APIs require the GL context, which is main-thread-affine. |
| A\* polygon search + string-pulling | CPU | Detour is CPU-only; queries are sparse / branchy. |
| `NavCrowd` (path-following, avoidance) | CPU (main thread) | A few hundred walkers at most, each branching on its neighbours; it reads the navmesh and writes entity transforms, both on the CPU, and a GPU result would have to be read back in the same frame. |
| Polygon-edge extraction for debug overlay (`extractPolygonEdges`) | CPU produces line segments; renderer uploads + draws via `GL_LINES` | The CPU walks navmesh tiles → the renderer draws — no per-frame GPU compute originates here. |

No dual implementation. No GPU spec / parity test applies.

## 7. Threading model

Per CODING_STANDARDS §13.

| Caller thread | Allowed APIs | Locks held |
|---------------|--------------|------------|
| **Main thread** | `collectNavMeshGeometry`, `NavMeshBuilder`, `NavMeshBakeJob`, `NavMeshQuery`, `NavCrowd`, `NavAgentComponent`, `NavigationSystem`. | None. |
| **Worker thread** | `buildNavMesh`, on its own copy of the geometry. `NavMeshQuery::findPathWithStatus` is *re-entrant-safe within Detour's own constraints* but is not synchronised here — concurrent queries on the same `dtNavMeshQuery` are undefined. | — |

**The hand-over.** Worker and main thread share only a reference-counted state block: atomic progress and cancel flags, and a result the main thread reads once the job is done. The build is one tile, so it is one job; tiles (`dtTileCache`, Open Q2) would let it use several workers.

**Locking:** `engine/navigation` holds **no mutexes**. The job's completion orders the one hand-over.

## 8. Performance budget

60 FPS hard requirement → 16.6 ms per frame. Bake is editor-time (off-budget for steady-state runtime); query is the per-frame concern.

| Path | Budget | Measured (RX 6600, 1080p) |
|------|--------|----------------------------|
| `NavMeshQuery::findPathWithStatus` (≤ 256 polys, mid-scene) | < 0.5 ms | TBD — measure by Phase 11 audit |
| `NavMeshQuery::findNearestPoint` | < 0.1 ms | TBD — measure by Phase 11 audit |
| `NavMeshQuery::isPointOnNavMesh` | < 0.1 ms | TBD — measure by Phase 11 audit |
| `NavMeshBuilder::buildFromScene` (Tabernacle demo, ~30k tris) | < 500 ms (on a worker) | TBD — instrument via `getLastBuildTimeMs` and capture at next bake |
| `NavMeshBuilder::extractPolygonEdges` (full mesh) | < 5 ms (debug overlay refresh) | TBD — measure by Phase 11 audit |
| `NavigationSystem::update` | < 0.01 ms | TBD |
| `NavCrowd::update`, 20 walkers | < 0.1 ms | Not shown to hold. `NavCrowdTest.TwentyWalkersCost_1843` prints it and, in a Release build on the reference machine, fails above the budget. Three runs on that machine while it was busy took 87, 97 and 102 µs; a run on an idle machine is owed |

**Honesty note:** the budgets above are placeholders. `NavMeshBuilder` already records `m_lastBuildTimeMs` per bake (`nav_mesh_builder.h:58`); the editor's navigation panel shows it. Query budgets need Tracy markers — none exist today.

Profiler markers / capture points: `NavMeshBuilder` emits two `Logger::info` lines per bake (`Building navmesh from N vertices, M triangles` and `Built navmesh: P polygons in T ms`) — greppable in capture logs. No `glPushDebugGroup` markers (no GPU passes originate here).

## 9. Memory

| Aspect | Value |
|--------|-------|
| Allocation pattern | Heap, via Recast's own allocators (`rcAllocHeightfield`, `rcAllocCompactHeightfield`, `rcAllocContourSet`, `rcAllocPolyMesh`, `rcAllocPolyMeshDetail`) and Detour's (`dtAllocNavMesh`, `dtAllocNavMeshQuery`). All Recast intermediates are freed before `buildNavMesh` returns; only the final `dtNavMesh` + scratch query state survive. |
| Peak working set during bake | Tens of MB for a Tabernacle-scale scene (heightfield + compact heightfield are the two largest intermediates; both freed before return). Order of magnitude scales with `(scene AABB volume) / (cellSize² · cellHeight)`. |
| Resident working set after bake | Single-digit MB for the `dtNavMesh` blob + the 2048-node A\* search pool inside `dtNavMeshQuery`. |
| Ownership | `NavMeshBuilder` owns the `dtNavMesh*`. `NavMeshQuery` owns the `dtNavMeshQuery*` but **borrows** the `dtNavMesh*`. `NavigationSystem` owns one of each by value. |
| Lifetimes | Bake-to-rebake (a successful bake replaces the prior mesh). Query-to-shutdown (each `initialize` call replaces the prior query state). |

`NavMeshGeometry` is a second copy of every mesh while a bake runs; the worker frees it with its job.

## 10. Error handling

Per CODING_STANDARDS §11.

| Failure mode | Reported as | Caller's recourse |
|--------------|-------------|-------------------|
| Empty scene (no `MeshRenderer` entities) | `Logger::warning`; `startBakeNavMesh` and `buildFromScene` return `false` | The panel says the bake failed; the navmesh in use stays. |
| A setting Recast cannot use (such as a cell size of 0), a mesh point that is not a number, a grid too large for memory, or ground higher above the lowest point than Recast's layers reach | `Logger::error("[NavMeshBuilder] Not built: <reason>")` + `false`, before the grid is allocated | As above. |
| More walkable ground than Recast can number, or ground too many cells from the edge (`NavMeshBuildLimits`) | The same message, after the walkable filters | As above. |
| Recast intermediate failure (heightfield / rasterise / compact / erode / regions / contours / polymesh / detail) | `Logger::error("[NavMeshBuilder] Failed to <step>")` + intermediates freed + `false` | The panel says the bake failed; the navmesh in use stays. |
| Detour data assembly failure (`dtCreateNavMeshData`) | `Logger::error` + intermediates freed + `false` | As above. |
| Detour navmesh allocation / init failure | `Logger::error` + `dtNavMesh` freed if partially allocated + `false` | As above. |
| `NavMeshQuery::initialize(nullptr)` | Returns `false` (no log) | Caller must check return; `NavigationSystem::bakeNavMesh` does, and logs at that layer. |
| `dtNavMeshQuery::init` failure | `Logger::error("Failed to initialize query")` + frees query + `false` | Caller (`NavigationSystem`) treats bake as failed. |
| `findPath` / `findPathWithStatus` on uninitialised query | Returns empty `PathResult` (no log) | Caller treats as "no path." |
| `findPath` start / end off-mesh | Returns empty `PathResult` (no log) | Caller treats as "no path." Use `findNearestPoint` first to snap. |
| `findPath` partial (stops short: target unreachable, or path too long for one query) | `PathResult{waypoints non-empty, partial = true}` | AI consumer branches on `partial`, or on `gap` for the reason — re-plan, notify, give up. **Never** treat partial as arrival. |
| `NavCrowd::walkTo` with no way to the goal, or a walker off the navmesh | State `NO_WAY`, and it stands still | Send it elsewhere. With rounds, `CrowdSystem` tries the next one by itself. |
| `NavCrowd::walkTo` where the search for a way gives up | State `TOO_FAR`, and it stands still; `Logger::warning` once for each crowd | Send it to a place in between. With rounds as above. |
| More characters than `CrowdSystem::MAX_WALKERS` | `Logger::warning` once for each crowd; those past it stand still | Take some away. |
| No navmesh | `NavCrowd::initialize` returns `false`; characters stand still | Bake one. |
| `findNearestPoint` off-mesh | Returns the input point unchanged | Use `isPointOnNavMesh` to disambiguate. |
| Programmer error (null `Scene`, etc.) | UB | Fix the caller. |
| Out of memory | `std::bad_alloc` propagates | App aborts (matches CODING_STANDARDS §11). |

`Result<T, E>` / `std::expected` not yet adopted — see Open Q8.

## 11. Testing

| Concern | Test file | Coverage |
|---------|-----------|----------|
| `isPartialPathStatus` bit-extraction (partial and full-buffer bits, with success and failure) | `tests/test_nav_mesh_query.cpp` | Unit — no live navmesh required |
| A path too long for one query, and a search that gives up | `tests/test_nav_mesh_query.cpp` | Unit, over a hand-made navmesh |
| Bake from a scene, shared meshes, GL bindings, polygon edges | `tests/test_nav_mesh_builder.cpp` | GL context |
| Settings and scene sizes the bake refuses | `tests/test_nav_mesh_builder.cpp` | Unit |
| Bake on a worker: progress, second click, cancel, scene change, shutdown, failure, panel | `tests/test_nav_mesh_bake_job.cpp` | Unit + GL context |
| `NavMeshQuery::findPathWithStatus` empty / uninitialised query → empty `PathResult` with `partial = false` | `tests/test_nav_mesh_query.cpp` | Unit |
| Walking to a goal, passing, doorways, obstacles, long ways, no way, taking turns at the search, no navmesh, cost | `tests/test_nav_crowd.cpp` | Unit, over a navmesh built from hand-made ground |
| Characters walking with motion matching, round the player, also in a full crowd; rounds; Play ending and starting again | `tests/test_crowd_system.cpp` | GL context |
| Saving and loading `NavAgentComponent` | `tests/test_scene_component_serializers.cpp` | Unit |
| Navigation editor panel state | `tests/test_navigation_panel.cpp` | Unit |

**Adding a test for `engine/navigation`:** drop a new `tests/test_<thing>.cpp` next to its peers; link against `vestige_engine` + `gtest_main` in `tests/CMakeLists.txt` (auto-discovered via `gtest_discover_tests`). Use `NavMeshQuery` / `NavMeshBuildConfig` directly without an `Engine` instance — only `collectNavMeshGeometry` and `NavMeshBuilder::buildFromScene` need a GL context (`GLTestFixture`); `buildNavMesh` takes a hand-written `NavMeshGeometry`.

## 12. Accessibility

`engine/navigation` produces no user-facing pixels or sound. Not applicable — pure simulation / data subsystem. The navigation **debug overlay** (polygon edges as `GL_LINES`) is rendered by the editor / debug-draw layer and inherits its colour/contrast contract from there; the line-segment data this subsystem produces carries no colour information.

## 13. Dependencies

| Dependency | Type | Why |
|------------|------|-----|
| `engine/scene/scene.h`, `entity.h`, `mesh_renderer.h`, `component.h` | engine subsystem | `buildFromScene` walks entities; `NavAgentComponent` derives from `Component`. |
| `engine/animation/motion_matching_component.h` | engine subsystem | The bake leaves out what has one. |
| `engine/core/job_system.h` | engine subsystem | Runs the bake. |
| `engine/core/i_system.h`, `engine.h`, `event_bus.h`, `system_events.h`, `logger.h` | engine subsystem | `NavigationSystem` is an `ISystem`; publishes `NavMeshBakedEvent`; logs build / query failures. |
| `RecastNavigation::Recast` | external (third-party, ZLib) | Voxel pipeline, walkable surface extraction, polymesh build. |
| `RecastNavigation::Detour` | external (third-party, ZLib) | Navmesh data format, A\* path search, query API. |
| `RecastNavigation::DetourCrowd` | external (third-party, ZLib) | Path-following and avoidance behind `NavCrowd`. |
| `<glm/glm.hpp>` | external | `vec3` for waypoint / endpoint types. |
| `<glad/gl.h>` | external | `glGetBufferSubData` etc. for vertex / index readback during bake. (Pulled in via `nav_mesh_builder.cpp` only.) |
| `<chrono>`, `<cstring>`, `<vector>` | std | Build-time measurement; aliasing-safe `memcpy` of vertex bytes; flat geometry buffers. |

**Recast/Detour version posture (CLAUDE.md Rule 5):** pinned at `v1.6.0` via the Recast `FetchContent_Declare` in `external/CMakeLists.txt`. Verified 2026-04-28 against <https://github.com/recastnavigation/recastnavigation/releases> — **v1.6.0 remains the latest stable release** ("includes a number of bug fixes and improvements from the past few years and maintains backwards compatibility with 1.x versions"). No upstream successor as of this spec date; the pin is current.

**Direction:** consumed by `engine/editor/panels/navigation_panel.h`, `engine/systems/navigation_system.h` (host) and `engine/systems/crowd_system.h`. `engine/navigation` itself depends only on `engine/scene/` (read-only), `engine/core/` (logger / events) and one component type of `engine/animation/`. It must **not** depend on the editor or any concrete AI consumer.

## 14. References

Cited research / authoritative external sources:

- Recast Navigation. *Recast Navigation — Industry-standard navigation-mesh toolset for games* (current docs, 2026). <https://recastnav.com/> and <https://github.com/recastnavigation/recastnavigation>
- Recast Navigation. *Introduction* (current docs) — single-tile vs tiled navmesh trade-offs, agent-config best practice (radius / height / max-slope / max-step). <https://recastnav.com/md_Docs_2__1__Introduction.html>
- Recast Navigation. *Releases — v1.6.0 (latest)*. <https://github.com/recastnavigation/recastnavigation/releases>
- Recast Navigation maintainers. *Detour: Pathfinding and Navigation* (DeepWiki, indexed Dec 2025). Tile cache, off-mesh connections, dynamic obstacles via `dtTileCache` + `addCylinderObstacle` / `addBoxObstacle` / `removeObstacle` + `tileCache.update(navMesh)`. <https://deepwiki.com/recastnavigation/recastnavigation/3-detour:-pathfinding-and-navigation>
- Isaac Mason. *recast-navigation-js — Worker-thread navmesh build* (2025–2026). Pattern: build tiles in a worker, transfer the `Uint8Array` result to the main thread, hot-swap into the live navmesh — the shape of `NavMeshBakeJob`. <https://recast-navigation-js-docs.isaacmason.com/>
- Recast Navigation. *Development Roadmap* (current docs). <http://recastnav.com/md_Docs_2__99__Roadmap.html>
- Mikko Mononen. *Recast Navigation — original Recast paper / talk materials* (foundational, still authoritative for the voxel pipeline this spec implements).

Internal cross-references:

- `CODING_STANDARDS.md` §11 (errors), §12 (memory), §13 (threading), §17 (CPU/GPU), §18 (public API), §27 (units: metres / Y-up / RH).
- `CLAUDE.md` rules 1, 5, 7 (research-first, library currency, CPU/GPU placement).

## 15. Open questions

| # | Question | Owner | Target |
|---|----------|-------|--------|
| 1 | **Resolved.** `NavCrowd` wraps `DetourCrowd`: it comes with the pinned Recast, and does path-following, avoidance and pushing apart in one. | milnet01 | done |
| 2 | Adopt `dtTileCache` (tile-based navmesh + temporary box / cylinder obstacles) for dynamic-obstacle scenarios — needed once destruction / movable doors / placed props affect routes. | milnet01 | Phase 11 entry |
| 3 | **Resolved.** `CrowdSystem` walks characters through `MotionMatchingComponent::carry`. | milnet01 | done |
| 4 | Off-mesh connections (`dtOffMeshConnection`) — author-tagged jumps / ladders / portal links. Pipeline supports them (the edge extractor already skips `DT_POLYTYPE_OFFMESH_CONNECTION`); needs a scene-side authoring representation. | milnet01 | Phase 11 entry |
| 5 | Persist baked navmesh to disk so editor sessions don't re-bake on every load (Detour's `dtNavMesh` serialises to a binary blob; needs versioning + a `.navmesh` sidecar). | milnet01 | Phase 11 entry |
| 7 | **Resolved.** The vertex stride comes from `sizeof(Vertex)`. Kept at this number because other sections cite §15 by number. | milnet01 | done |
| 8 | Migrate `NavMeshBuilder::buildFromScene` and `NavMeshQuery::initialize` from `bool` returns to `Result<T, NavError>` once the codebase-wide `Result` / `std::expected` policy lands. | milnet01 | post-MIT release (Phase 12) |

## 16. Spec change log

| Date | Spec version | Author | Change |
|------|--------------|--------|--------|
| 2026-04-28 | 1.0 | milnet01 | Initial spec — `engine/navigation` Recast/Detour-backed pipeline, formalised post-Phase 10.9 audit. Recast pin verified at v1.6.0 (current upstream stable). |
| 2026-12-29 | 1.1 | milnet01 | 3D_E-1843: `NavCrowd` and what `NavAgentComponent` holds; characters left out of a bake; Open Q1 and Q3 resolved. |
| 2026-12-30 | 1.2 | milnet01 | 3D_E-1843: `NavAgentComponent` saved in scenes; long ways walked in parts; ways looked up in turn; steps per update capped; the bake leaves out characters with what they wear, not every skinned mesh. |
