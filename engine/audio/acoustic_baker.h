// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_baker.h
/// @brief AX3 B3 — offline acoustic bake driver + sidecar artifact.
///
/// Turns a scene's static physics geometry + acoustic probes into per-probe
/// impulse-response `.wav` sidecars plus an `acoustics_index.json`, so the
/// runtime (B4) can feed the nearest probe's IR to the reverb convolution slot.
///
/// Split into pure/testable pieces (triangle → facet merge, geometry
/// fingerprint, WAV write; `estimateRoom` in `room_estimate.h`) and two physics/scene-facing drivers. The
/// heavy per-probe math is the pure `bakeProbeIr` (`acoustic_bake.h`): the
/// synchronous `bakeScene` (CLI) runs it across MT2 workers, while the editor's
/// background bake (`AcousticBakeJob`) runs it probe after probe on a single
/// worker. Only facet extraction touches Jolt and must stay on the main thread
/// (`getSurfaceMaterial` / `GetTrianglesStart` take body locks).
///
/// Facet-source deviation from the design (§6.2): the design names each static
/// `RigidBody`'s stored `collisionVertices/Indices` as the *primary* source and
/// Jolt `GetTrianglesStart/Next` as a *fallback* for box/hull bodies. Since box
/// walls (the common architectural case) carry no stored mesh and the Jolt
/// decode covers every shape type uniformly — box, hull, mesh, sphere, capsule —
/// this uses the single Jolt path for all bodies. Simpler, one code path, and
/// exactly the decode the design already specifies; documented per Rule 5.
#pragma once

#include "audio/acoustic_bake.h"
#include "physics/surface_material.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Vestige
{

class Scene;
class PhysicsWorld;
class JobSystem;

/// @brief A world-space triangle tagged with its body's surface material — the
///        raw output of static-geometry extraction, before coplanar merge.
struct BakeTriangle
{
    glm::vec3 v0 = glm::vec3(0.0f);
    glm::vec3 v1 = glm::vec3(0.0f);
    glm::vec3 v2 = glm::vec3(0.0f);
    SurfaceMaterial material = SurfaceMaterial::Default;
};

/// @brief One acoustic probe to bake, as gathered from the scene.
struct BakeProbe
{
    std::uint32_t id = 0;               ///< Owning entity id, new on each scene load; only names files and log lines.
    glm::vec3 position = glm::vec3(0.0f);
    float influenceRadius = 10.0f;
};

/// @brief A baked probe as recorded in `acoustics_index.json`.
struct BakedProbeRecord
{
    std::uint32_t id = 0;
    glm::vec3 position = glm::vec3(0.0f);
    float influenceRadius = 10.0f;
    std::string irFile;                 ///< Bare filename, e.g. "probe_7_g3_4120x1.wav" (probe 7, bake generation 3, bake tag).
    float roomVolumeM3 = 0.0f;          ///< Of the room round this probe.
    float rt60Seconds = 0.0f;           ///< How long that room rings (Sabine).
    float wetGain = 0.0f;               ///< How loud its reverb is (`roomWetGain`).
};

/// @brief `version` in the `acoustics_index.json` a bake writes. Version 1 has
///        no `wetGain` and gave every probe the size of the whole scene, so
///        its rooms ring for the wrong time: such a bake still plays, but
///        counts as out of date.
inline constexpr int kAcousticsIndexVersion = 2;

/// @brief The product of a bake: the merged facets (for debug/inspection),
///        the staleness fingerprint, and the written probe
///        records. `ok` is false (with empty vectors) when the scene has no
///        static geometry or no probes — logged, not a hard error.
struct AcousticBakeResult
{
    bool ok = false;
    std::vector<ReflectingFacet> facets;
    std::uint64_t geometryFingerprint = 0;
    std::vector<BakedProbeRecord> probes;
    /// The sidecar already matched this geometry, probe set and `BakeParams`,
    /// so nothing was baked or written; `probes` are the existing records.
    bool upToDate = false;
    /// The bake stopped on `AcousticBakeProgress::cancelRequested`; the
    /// previous sidecar is untouched.
    bool cancelled = false;
};

/// @brief Shared between a bake running off the main thread and its owner:
///        the worker counts finished probes, the owner may ask it to stop.
struct AcousticBakeProgress
{
    std::atomic<int> probesDone{ 0 };
    std::atomic<int> probesTotal{ 0 };
    std::atomic<bool> cancelRequested{ false };  ///< Best effort: checked before each probe and just before the commit's rename.
    /// Called on the baking thread after each probe with the new
    /// `probesDone`; may be empty. Tests use it to hold a bake mid-way.
    std::function<void(int)> onProbeBaked;
};

/// @brief Everything a bake reads from the scene and physics world, copied out
///        on the main thread so the rest of the bake can run on any thread.
struct AcousticBakeInputs
{
    std::vector<BakeTriangle> triangles;
    std::vector<BakeProbe> probes;
};

// --- Pure, testable helpers -------------------------------------------------

/// @brief Merge coplanar, same-material triangles into `ReflectingFacet`s,
///        summing their areas (the `Sᵢ` Sabine needs). Greedy clustering: a
///        triangle joins an existing facet whose plane matches within
///        `mergeToleranceDeg` (normal angle) and a small offset epsilon, else
///        starts a new facet. Plane orientation is irrelevant to the
///        image-source reflection, so `n` and `-n` are treated as the same
///        plane. Degenerate (zero-area) triangles are dropped.
std::vector<ReflectingFacet> mergeTrianglesToFacets(const std::vector<BakeTriangle>& tris,
                                                    float mergeToleranceDeg);

/// @brief Deterministic 64-bit fingerprint of the baked geometry + probe set,
///        so an unchanged scene re-bake can be skipped (§6.4). Order-sensitive
///        by construction (facets/probes come from a stable scene walk).
std::uint64_t geometryFingerprint(const std::vector<ReflectingFacet>& facets,
                                  const std::vector<glm::vec3>& probePositions);

/// @brief Write a mono impulse response as a 32-bit IEEE-float WAV (design
///        §6.2 step 3: baker writes float-in-WAV; runtime `AudioClip` decodes
///        to s16). Returns false on I/O error (logged).
bool writeIrWav(const std::string& path, const std::vector<float>& ir, int sampleRate);

// --- Physics/scene-facing drivers (MAIN THREAD) -----------------------------

/// @brief Decode world-space triangles from a set of static Jolt bodies via
///        `Shape::GetTrianglesStart/Next`, tagging each with the body's
///        `SurfaceMaterial` (`PhysicsWorld::getSurfaceMaterial`). MAIN-THREAD
///        ONLY (body locks). `outUntaggedCount` receives the number of bodies
///        that read back `SurfaceMaterial::Default` (the caller warns).
std::vector<BakeTriangle> extractStaticTriangles(const PhysicsWorld& world,
                                                 const std::vector<JPH::BodyID>& bodies,
                                                 int& outUntaggedCount);

/// @brief Bake every probe (MT2 `parallelFor` over the pure `bakeProbeIr`) and
///        write `<outputDir>/probe_<id>_g<generation>.wav` +
///        `<outputDir>/acoustics_index.json`. `facets`/`roomVolumeM3` are the
///        already-extracted geometry, one room that every probe stands
///        in; probes are independent so they parallelise cleanly. Returns the populated result (`ok` false + no
///        files written if `probes` is empty).
///
/// Skips the bake (`upToDate`, nothing written) when the existing index has
/// the same geometry fingerprint, `BakeParams`, sample rate and probe
/// positions and radii and every IR it names exists (design §6.4). Probe ids
/// may differ: they change with each load of the scene. Otherwise each bake writes its
/// IRs as `probe_<id>_g<generation>_<pid>x<counter>.wav` — names the live
/// index never uses and no other bake, in any process, shares — then replaces
/// the index by renaming a temporary file over it. That rename is the commit,
/// so a process crash or a failed write leaves the previous index and its IRs
/// intact. Nothing is flushed to disk first, so a power loss is not covered.
/// After the commit, IRs of older generations the index no longer names are
/// removed; newer ones (another bake in flight) are left alone.
///
/// Cancelling (`AcousticBakeProgress::cancelRequested`) is best effort: it is
/// checked before each probe and again just before the rename, but a cancel
/// that arrives during the rename itself may still commit a complete,
/// consistent bake.
AcousticBakeResult bakeAndWrite(const std::vector<ReflectingFacet>& facets,
                                float roomVolumeM3,
                                const std::vector<BakeProbe>& probes,
                                const BakeParams& params,
                                JobSystem& jobs,
                                const std::string& outputDir);

/// @brief MAIN THREAD. Walks `scene` for static `RigidBody`s and
///        `AcousticProbeComponent`s and decodes their triangles
///        (`extractStaticTriangles`) — the only part of a bake that touches
///        Jolt. Warns when a static body is untagged.
AcousticBakeInputs gatherBakeInputs(Scene& scene, const PhysicsWorld& world);

/// @brief Any thread. The rest of `bakeScene` from gathered inputs: facet merge,
///        then `bakeAndWrite`'s up-to-date check, bake and commit, each probe
///        with its own room (`estimateRoom`), and the probes baked one after another on the calling thread. `progress`
///        (may be null) counts probes and carries the cancel request.
///        `checkOnly` stops after the up-to-date check and writes nothing:
///        `upToDate` then says whether the sidecar still matches the scene.
AcousticBakeResult bakeInputsAndWrite(const AcousticBakeInputs& inputs,
                                      const BakeParams& params,
                                      const std::string& outputDir,
                                      AcousticBakeProgress* progress,
                                      bool checkOnly);

/// @brief Full driver: work out every entity's world position and create the
///        Jolt bodies of any `RigidBody` that has none yet (before the first
///        frame, as in the CLI, neither is done), walk `scene` for static `RigidBody`s and
///        `AcousticProbeComponent`s, extract facets (main thread), then
///        `bakeAndWrite` into `outputDir` (`<scene>_acoustics/`), all before
///        returning. The headless CLI (B5) calls this; the editor button runs
///        the same work through `AcousticBakeJob`, off the main thread.
AcousticBakeResult bakeScene(Scene& scene,
                             PhysicsWorld& world,
                             JobSystem& jobs,
                             const std::string& outputDir,
                             const BakeParams& params);

} // namespace Vestige
