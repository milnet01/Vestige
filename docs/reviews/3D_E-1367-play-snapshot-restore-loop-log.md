# 3D_E-1367 — loop log

## Cold-eyes loop log

| Loop | Date | Lanes | Q1 | Q2 | Q3 | Verified | Fixed | Outcome |
|---|---|---|---|---|---|---|---|---|
| impl | 2026-12-08 | 0 | 0 | 0 | 0 | 0 | 0 | Implementation row; no reviewer dispatched. Building it found the restore's SceneUnloadedEvent would make SceneEnvironmentReset wipe terrain, foliage and grass: added Replacement::Kind::Restore and SceneUnloadedEvent::restoring (INV-10). Also: velocity zeroed only when the paused body is moved; PlaySession named and its tests renamed (INV-8), its no-editor half now a code-read row; capture failure logs instead of notifying; active camera restored; capture measured 5.29 ms on the meadow. |
| impl-2 | 2026-12-08 | 2 | 0 | 0 | 0 | 0 | 0 | Code review, not a spec review: two review-lane helpers read the built change. Spec-relevant fixes: restore no longer aborts on a throwing entity and counts skips; a non-restoring unload drops the copy (INV-11); the root keeps its id and the active flag is carried; unregistered components named as a failure mode. |
