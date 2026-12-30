# 3D_E-1843 — review loop log

Rows for [`docs/specs/3D_E-1843-living-people.md`](../specs/3D_E-1843-living-people.md).
Written by `review-contract`, one row per loop, oldest first.

## Cold-eyes loop log

| Loop | Date | Lanes | Q1 | Q2 | Q3 | Q4 | Verified | Fixed | Outcome |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 2026-12-30 | 2 (neutral-lane, one Opus and one Sonnet, each holding every question; genre spec, pinned) | 1 | 5 | 4 | 1 | 10 | 10 | 11 findings, 10 verified and fixed, 1 dismissed. Five were found while building the packet and fixed before dispatch: `wary` stepped aside, which is not one of the moves [Q2]; being told of a deed could count as witnessing it [Q2]; strength had two scales [Q2]; `setSeed()` had no owner, and clips made on a worker thread would have made two runs differ [Q3]; raising a deed allocates, which INV-9 forbade [Q4]. Both lanes: `people.json` had no keys for a personality or a deed [Q3]. Opus lane: the look of the head overwrote fields that scenes save [Q2]. From the lanes' open questions: priorities and usual moods, on which INV-4 rests, were not given [Q2]; a crate still in the player's hands made nobody the doer [Q3]; *Save* could lose what a half-read file held [Q3]. Dismissed [Q1]: that a turn of the entity's transform would survive. `Entity::getWorldMatrix` returns the matrix of the last scene update, so `MotionMatchingSystem` writes the old heading over it. Open question resolved clean: the label's size is `MindSystem`'s to set. Times in milliseconds, and whether the grab lets the stand be set upright, cannot be judged by reading and were judged for consistency only. |
