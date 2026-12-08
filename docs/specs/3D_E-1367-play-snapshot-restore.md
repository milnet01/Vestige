<!-- ants-spec-format: 1 -->
# 3D_E-1367 — Pause physics in Edit mode and restore the scene after Play

**Status:** spec draft (2026-12-08).
**Kind:** implement.
**Source:** ROADMAP 3D_E-1367 (user decision 2026-12-07).
**Pairs with:** 3D_E-1366 (editor silent in Edit mode).

**Layman:** While you edit, nothing falls or rolls; a test run in Play no longer moves things in your level for good.

## 1. Goal

In Edit mode the Jolt simulation does not step, and an object with a dynamic
rigid body stays where the author puts it. Entering Play takes an in-memory
copy of the active scene's entities; leaving Play puts that copy back, with
every entity keeping the id it had, so undo history and selection still point
at the right objects.

## 2. Problem

1. **Physics runs while editing.** `Engine::run`'s physics block calls
   `PhysicsWorld::update` with no editor-mode check, so in Edit mode crates
   fall, roll and settle while the author is placing them.
2. **Moving a dynamic body in the editor does not stick.** `RigidBody::syncTransform`
   copies the Jolt pose into the entity for every `BodyMotionType::DYNAMIC`
   body on every scene update. A gizmo move in Edit mode is overwritten by the
   body's old pose on the next frame.
3. **Play changes the level for good.** Whatever moved, broke or was destroyed
   during Play stays that way after Escape returns to Edit, and the next save
   writes it.
4. **A reload would break undo.** The obvious restore, `SceneSerializer`
   writing and re-reading the scene, gives every entity a new id:
   `Entity::Entity` takes `s_nextId++` and `EntitySerializer::deserializeEntity`
   reads no id. Every editor command stores its target as an id
   (`TransformCommand`, `EntityPropertyCommand`, `DeleteEntityCommand` and the
   rest under `engine/editor/commands/`), and `Selection` holds ids. A restore
   with new ids leaves the undo stack pointing at nothing.

## 3. Scope decisions (agreed with the user)

- **Pause and restore, as Unity and Unreal do** — the user, 2026-12-07, chosen
  from offered options. Not re-asked.
- Mechanism choices below are delegated (user standing instruction: technical
  questions are Claude's to decide).

## 4. Design

### 4.1 Physics pause

`PhysicsWorld` gains a paused flag:

```cpp
void setPaused(bool paused);
bool isPaused() const;
```

While paused:

- `PhysicsWorld::update` (both overloads) returns at once: no Jolt step, no
  fixed-step callback, so no character-controller step and no
  `checkBreakableConstraints`.
- `RigidBody::syncTransform` treats a `DYNAMIC` body as it treats a
  `KINEMATIC` one: entity to body, from the entity's world matrix, through
  `PhysicsWorld::holdBodyAt`. That moves the body only when its pose differs
  from the entity's, and then also sets its linear and angular velocity to
  zero; an untouched body costs a read.

`PhysicsSceneSync::step`, the static-collider rebuild and the terrain
collider rebuild keep running in Edit mode: bodies still exist for the
collider overlay (View > Physics Colliders) and for picking.

The engine drives the flag from a `ScenePlaybackGate`
(`engine/core/scene_playback_gate.h`) attached to its own bus: paused exactly
when the gate reads "not playing". A game with no editor never receives the
event, the gate reads "playing", and physics runs as today.

### 4.2 The snapshot

A new class in the editor subsystem, `engine/editor/play_snapshot.{h,cpp}`
(the session that drives it is §4.3's):

```cpp
class PlaySnapshot
{
public:
    /// Copies every entity of @p scene, with its id. Replaces an earlier copy.
    bool capture(const Scene& scene, const ResourceManager& resources);

    /// Puts the copy back into the scene it was taken from and drops it.
    /// Does nothing when there is no copy or @p scene is not that scene.
    bool restore(Scene& scene, ResourceManager& resources);

    bool hasSnapshot() const;
    void clear();
};
```

- **What is copied:** the entity tree and its components — exactly what
  `SceneSerializer` writes for entities — held as a `nlohmann::json` value in
  memory. Nothing is written to disk. Terrain, foliage, fog and music are not
  copied: no Play-mode system changes them today.
- **Ids:** the snapshot form adds an `"id"` key to each entity object.
  `deserializeEntity` gains an id-keeping mode used only by `restore`; the
  scene file on disk never carries the key and its `format_version` does not
  change. `Entity::restoreId`, documented as restore-only, gives an entity
  its recorded id (an id of 0 is ignored). `s_nextId` is never lowered, so an
  id handed out during Play is not reused. The scene root keeps its id too,
  since commands that recorded a top-level parent hold it. The snapshot form
  also carries each entity's active flag, which a scene file does not. The
  active camera is recorded by entity id and set again after the restore.
- **Restore** empties and refills the scene inside one `Scene::Replacement`,
  the same route File > Open takes (3D_E-0730), so systems hear one
  `SceneUnloadedEvent` and one `SceneLoadedEvent`. It opens the replacement
  as `Scene::Replacement::Kind::Restore`, which sets
  `SceneUnloadedEvent::restoring`; `SceneEnvironmentReset` ignores such an
  unload, so the terrain, foliage and grass that the copy does not hold stay. Destroying the old
  entities destroys their Jolt bodies (`RigidBody`'s destructor), and the next
  `PhysicsSceneSync::step` makes fresh ones at the restored poses.
- **After restore** the editor drops from `Selection` any id the scene no
  longer has (an entity spawned in Play). The undo history is untouched.
  Neither capture nor restore marks the scene dirty.

### 4.3 When it runs

`engine/editor/play_session.{h,cpp}`: a `PlaySession` holds the
`PlaySnapshot` and a `ScenePlaybackGate`, and runs the table below. The
engine makes one only when it has an editor, attaches it before the editor
announces its mode, and calls `PlaySession::captureIfPlaying` after, because
a start in Play announces no change.

| Event | Action |
|---|---|
| Edit → Play (Escape, the Play intents in `Engine::run`) | `capture` the active scene, then unpause |
| Play → Edit | pause, then `restore` |
| Engine starts in Play with an editor (`--play`, visual tests, demo fly-through) | `capture` once the startup scene is loaded |
| Quit requested while in Play | return to Edit first (which restores), then ask about unsaved changes |

The last row matters because File menu saving runs from the Edit UI; without
it a save from the quit dialog would write the played scene.

## 5. Invariants

- **INV-1** — While the gate reads "not playing", `PhysicsWorld::update` moves
  no body: a dynamic box placed in the air keeps its position over 120 updates.
  *Test:* `tests/test_physics_world.cpp` — `PhysicsWorld.PausedWorldDoesNotStep`.
  *Breaks when:* `update` ignores the paused flag; the box falls.

- **INV-2** — While paused, moving the entity of a dynamic body moves the body:
  after `syncTransform`, the body's position equals the entity's world
  position and its velocity is zero.
  *Test:* `tests/test_rigid_body.cpp` — `RigidBody.PausedDynamicFollowsEntity`.
  *Breaks when:* `syncTransform` keeps copying body to entity for dynamic
  bodies while paused; the entity snaps back to the old pose.

- **INV-3** — Capture then restore gives back the same scene: serialising the
  scene with `SceneSerializer::serializeToString` after a capture, a set of
  Play-style changes (an entity moved, one deleted, one created, a component
  value changed) and a restore yields the same string as before the capture.
  *Test:* `tests/test_play_snapshot.cpp` (new) — `PlaySnapshot.RestoreMatchesCapture`.
  *Breaks when:* restore misses a component, keeps the created entity or
  loses the deleted one.

- **INV-4** — Every entity id present at capture is present after restore,
  naming the same entity (same name and parent), and `Entity::s_nextId` is not
  lower than before the restore.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySnapshot.RestoreKeepsIds`.
  *Breaks when:* restore deserialises through the plain path, which hands out
  new ids. INV-3 cannot catch this, because the scene string carries no ids.

- **INV-5** — An undo recorded in Edit before Play still undoes the right
  entity after leaving Play: a `TransformCommand` on entity A, then capture,
  restore, and `CommandHistory::undo` puts A back at its old position.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySnapshot.UndoSurvivesRestore`.
  *Breaks when:* ids change on restore; the undo finds no entity.

- **INV-6** — The scene file never carries the snapshot's ids: a scene saved
  after a capture and restore has no `"id"` key on any entity, and its
  `format_version` is still `SceneSerializer::CURRENT_FORMAT_VERSION`.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySnapshot.SaveCarriesNoIds`.
  *Breaks when:* the id key is written by `serializeEntity` on every path.

- **INV-7** — Restore into a scene other than the captured one changes
  nothing and keeps no copy.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySnapshot.RestoreIntoOtherSceneIsRefused`.
  *Breaks when:* restore ignores which scene it was taken from and fills
  another scene with the copy.

- **INV-8** — `PlaySession` follows the table in §4.3: publishing Edit pauses
  physics and restores nothing; Play captures and unpauses; Edit again pauses
  and restores; and a start in Play captures on `captureIfPlaying`.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySession.ModeChangesDriveSnapshotAndPause`, `PlaySession.StartInPlayCapturesOnRequest`.
  *Breaks when:* the gate is not attached, or Edit does not pause.

- **INV-9** — A quit requested in Play restores before the unsaved-changes
  question, so a save from that dialog writes the Edit-mode scene.
  *Test:* manual recipe — open a scene with a dynamic crate, make one edit so
  the scene is dirty, press Escape to Play, let the crate fall, press Ctrl+Q,
  choose Save; reopen the file and see the crate where it was placed.
  *Breaks when:* `requestQuit` runs without leaving Play first.

- **INV-11** — A scene opened while Play holds a copy is never overwritten by
  it: a `SceneUnloadedEvent` not marked `restoring` drops the copy, and
  leaving Play then restores nothing.
  *Test:* `tests/test_play_snapshot.cpp` — `PlaySession.SceneOpenedDuringPlayDropsTheCopy`.
  *Breaks when:* only the `Scene*` is compared; File > Open refills the same
  scene object, so the check passes and the opened scene is replaced.

- **INV-10** — A restore leaves the terrain and foliage in place: an unload
  announced by a `Kind::Restore` replacement carries `restoring`, and
  `SceneEnvironmentReset` does not empty them for it. Any other replacement
  still does (3D_E-1067).
  *Test:* `tests/test_scene_environment_reset.cpp` — `SceneEnvironmentResetTest.RestoringTheSameSceneKeepsTheWorld`.
  *Breaks when:* the restore announces a plain unload; leaving Play then wipes
  the meadow's ground and plants.

## 6. Failure modes

- **Capture fails** (serialisation throws): Play still starts, a warning is
  logged that Play changes will be kept, and restore does nothing. Refusing Play would block the user over a copy they may not need.
- **Restore fails for one entity** (a component that will not deserialise,
  or one that throws): that entity is logged and skipped, the rest are
  restored, and the restore log line counts the skips. The scene is already
  empty at that point, so nothing may abort the loop.
- **A component type with no registered serialiser** is not in the copy, so
  leaving Play removes it from the editing session, as a save already drops
  it (`serializeEntity` warns on capture).
- **A system holds an `Entity*` across the restore.** Restore destroys every
  entity object, as File > Open does. A system that survives Open survives
  this; one that does not is already a File > Open bug.
- **Joints:** `JointComponent::connectedEntityId` is an entity id. Because
  restore keeps ids, joints reconnect. (Saving to disk does not keep ids — see
  §9.)
- **Large scenes:** capture costs one serialisation of the entity tree, as an
  autosave does; restore costs one entity load, including rebuilding
  procedural meshes. Both happen on the frame of the mode change, so that
  frame hitches. See §13.

## 7. Tests

| Test | Locks |
|---|---|
| `tests/test_physics_world.cpp` — `PausedWorldDoesNotStep` | INV-1 |
| `tests/test_rigid_body.cpp` — `PausedDynamicFollowsEntity` | INV-2 |
| `tests/test_play_snapshot.cpp` (new) | INV-3, INV-4, INV-5, INV-6, INV-7, INV-8, INV-11 |
| `tests/test_scene_environment_reset.cpp` — `RestoringTheSameSceneKeepsTheWorld` | INV-10 |
| manual recipe in INV-9 | INV-9 |

Each automated test is seen to fail before its code lands: INV-1 and INV-2
against today's `PhysicsWorld` and `RigidBody`; INV-4 and INV-5 with restore
using the plain deserialise path; INV-6 with the id key written on every path.

## 8. Alternatives considered (and rejected)

- **Snapshot only transforms and body velocities.** Cheap and keeps ids for
  free, but misses entities destroyed or spawned in Play
  (`DestructionSystem`, scripts) and changed component values, so "every
  object back where it was" would not hold.
- **Save to a temporary file and reload it.** Writes to disk for no reason,
  and the plain load path gives new ids (§2 item 4), which breaks undo.
- **Run Play in a duplicate scene**, as Unreal's Play-in-Editor duplicates its
  world. Leaves the edited scene untouched, but every system that reads "the
  active scene" would need to be pointed at the copy and back; far wider than
  this item.
- **Announce the restore as a plain scene replacement.** Found false at
  implementation: `SceneEnvironmentReset` empties terrain, foliage and grass
  on every unload, so each return from Play would wipe the meadow. The
  restore now announces itself (INV-10) rather than hiding the unload,
  because systems that track entities still need it.
- **Clear the undo history on leaving Play.** Makes a plain reload safe, but
  throws away the author's undo every time they test.

## 9. Out of scope

- Cloth, particles and scripts still update in Edit mode; this item pauses Jolt
  rigid bodies only — deferred; not yet queued.
- Scene files do not keep entity ids, so a joint to another entity may not
  reconnect after save and reload — to be filed as its own roadmap item after
  checking it reproduces.
- Restoring terrain, foliage, fog or music after Play (§4.2) — deferred; not
  yet queued.

## 10. What checks this

| Rule | What catches a breach |
|---|---|
| INV-1 | `tests/test_physics_world.cpp`::`PausedWorldDoesNotStep` |
| INV-2 | `tests/test_rigid_body.cpp`::`PausedDynamicFollowsEntity` |
| INV-3 | `tests/test_play_snapshot.cpp`::`RestoreMatchesCapture` |
| INV-4 | `tests/test_play_snapshot.cpp`::`RestoreKeepsIds`, `RestoreKeepsActiveFlagAndRootId` |
| INV-5 | `tests/test_play_snapshot.cpp`::`UndoSurvivesRestore` |
| INV-6 | `tests/test_play_snapshot.cpp`::`SaveCarriesNoIds` |
| INV-7 | `tests/test_play_snapshot.cpp`::`RestoreIntoOtherSceneIsRefused` |
| INV-8 | `tests/test_play_snapshot.cpp`::`ModeChangesDriveSnapshotAndPause`, `StartInPlayCapturesOnRequest` |
| INV-10 | `tests/test_scene_environment_reset.cpp`::`RestoringTheSameSceneKeepsTheWorld` |
| INV-11 | `tests/test_play_snapshot.cpp`::`SceneOpenedDuringPlayDropsTheCopy` |
| Engine makes a `PlaySession` only with an editor | **nothing** — one `if (m_editor)` in `Engine::initialize`; no test builds an engine with an editor |
| INV-9 | **nothing** — manual recipe only; the quit dialog is ImGui and no test drives it |
| §13 timing figures | **nothing** — each capture and restore logs its time (`Play: copied …`, `Play: restored …`); no test bounds it |

## 11. Cross-doc impact

- `CHANGELOG.md`: one entry, with the capture and restore times measured on
  the meadow scene.
- `ROADMAP.md`: 3D_E-1367's body names this spec; a new item for the joint-id
  save defect if it reproduces.
- 3D_E-0730's `Scene::Replacement` contract is used as written; this item
  adds `Kind` and `SceneUnloadedEvent::restoring` beside it, and changes
  none of its invariants. `SceneEnvironmentReset`'s header says it skips a
  restoring unload.

## 12. Cold-eyes loop log

Rows live in `../reviews/3D_E-1367-play-snapshot-restore-loop-log.md`.

## 13. Resource cost

- **Memory:** one JSON copy of the active scene's entities while in Play;
  freed on restore. No growth across Play sessions: `capture` replaces any
  earlier copy.
- **Time:** one hitch frame on each mode change. Budget set here: capture
  under 100 ms and restore under 2 s on the meadow scene on the dev hardware,
  Release build. Measured 2026-12-08: capture 5.29 ms (headless
  `--demo-flythrough`, Release, machine under load about 11). Restore not
  yet measured: it needs a return from Play, which no headless run makes;
  its log line gives the figure on first use. The demo fly-through captures before its two-second warm-up,
  so the frame-floor check in `CLAUDE.md` is not affected.
- **Dependencies:** none new.

## 14. Migration / compatibility

None. The scene file format is unchanged (INV-6). A game with no editor
behaves as today (INV-8).
