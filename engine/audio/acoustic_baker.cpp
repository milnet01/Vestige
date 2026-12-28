// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_baker.cpp
/// @brief AX3 B3 — offline acoustic bake driver + sidecar artifact.

#include "audio/acoustic_baker.h"

#include "audio/acoustic_probe_component.h"
#include "audio/room_estimate.h"
#include "core/job_system.h"
#include "core/logger.h"
#include "physics/physics_scene_sync.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "utils/json_size_cap.h"

#include <Jolt/Jolt.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

#include <dr_wav.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <unordered_set>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace Vestige
{

namespace
{

using json = nlohmann::json;
namespace fs = std::filesystem;

/// FNV-1a 64-bit accumulator over raw object bytes (reading an object's
/// representation through `unsigned char*` is well-defined and warning-free).
struct Fnv1a
{
    std::uint64_t h = 1469598103934665603ULL;
    void mix(const void* data, std::size_t n)
    {
        const auto* p = reinterpret_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < n; ++i)
        {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
    }
    void mixFloat(float f)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        mix(&bits, sizeof(bits));
    }
};

/// The plane of a triangle as `(n, d)` with `n` unit, plus its area. `valid`
/// is false for a degenerate (zero-area) triangle.
struct TrianglePlane
{
    glm::vec4 plane = glm::vec4(0.0f);
    float area = 0.0f;
    bool valid = false;
};

TrianglePlane planeOfTriangle(const BakeTriangle& t)
{
    const glm::vec3 cross = glm::cross(t.v1 - t.v0, t.v2 - t.v0);
    const float len = glm::length(cross);
    if (len < 1e-8f)
    {
        return {};  // degenerate sliver — no reflecting surface
    }
    const glm::vec3 n = cross / len;
    return { glm::vec4(n, -glm::dot(n, t.v0)), 0.5f * len, true };
}

const char* const kIndexFileName = "acoustics_index.json";

/// Largest index the up-to-date check reads (the runtime loader's cap).
constexpr std::uintmax_t kMaxIndexBytes = 4ULL * 1024ULL * 1024ULL;

double millisecondsSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

/// Fingerprint of every bake setting, so a changed setting is never mistaken
/// for an up-to-date sidecar.
std::uint64_t bakeParamsFingerprint(const BakeParams& p)
{
    Fnv1a fnv;
    fnv.mix(&p.reflectionOrder, sizeof(p.reflectionOrder));
    fnv.mixFloat(p.speedOfSound);
    fnv.mix(&p.sampleRate, sizeof(p.sampleRate));
    fnv.mixFloat(p.maxIrSeconds);
    fnv.mixFloat(p.minIrSeconds);
    fnv.mix(&p.tailSeed, sizeof(p.tailSeed));
    fnv.mixFloat(p.coplanarMergeToleranceDeg);
    return fnv.h;
}

/// What the up-to-date check needs from an existing index. `valid` is false
/// when there is none or it cannot be read.
struct ExistingIndex
{
    bool valid = false;
    int version = 0;
    bool hasParamsFingerprint = false;  ///< False for an index written before it was recorded.
    std::uint64_t geometryFingerprint = 0;
    std::uint64_t paramsFingerprint = 0;
    int sampleRate = 0;
    std::uint64_t generation = 0;
    std::vector<BakedProbeRecord> records;
};

ExistingIndex readExistingIndex(const fs::path& dir)
{
    ExistingIndex out;
    const fs::path path = dir / kIndexFileName;
    std::error_code ec;
    if (!fs::is_regular_file(path, ec))
    {
        return out;
    }
    const std::optional<json> loaded =
        JsonSizeCap::loadJsonWithSizeCap(path.string(), "[AcousticBaker]", kMaxIndexBytes);
    if (!loaded || !loaded->is_object())
    {
        return out;
    }
    const json& j = *loaded;
    try
    {
        out.geometryFingerprint = j.at("geometryFingerprint").get<std::uint64_t>();
        out.sampleRate = j.at("sampleRate").get<int>();
        out.version = j.value("version", 0);
        if (j.contains("paramsFingerprint"))
        {
            out.paramsFingerprint = j.at("paramsFingerprint").get<std::uint64_t>();
            out.hasParamsFingerprint = true;
        }
        out.generation = j.value("generation", std::uint64_t{ 0 });
        for (const json& p : j.at("probes"))
        {
            BakedProbeRecord r;
            r.id = p.at("id").get<std::uint32_t>();
            const json& pos = p.at("position");
            r.position = glm::vec3(pos.at(0).get<float>(), pos.at(1).get<float>(),
                                   pos.at(2).get<float>());
            r.influenceRadius = p.at("influenceRadius").get<float>();
            r.irFile = p.at("ir").get<std::string>();
            r.roomVolumeM3 = p.value("roomVolumeM3", 0.0f);
            r.rt60Seconds = p.value("rt60Seconds", 0.0f);
            r.wetGain = p.value("wetGain", 0.0f);
            out.records.push_back(std::move(r));
        }
        out.valid = true;
    }
    catch (const json::exception&)
    {
        out = ExistingIndex{};  // Hand-edited or foreign — treat as no bake.
    }
    return out;
}

bool isBareFileName(const std::string& name)
{
    return !name.empty() && name != "." && name != ".." &&
           name.find('/') == std::string::npos && name.find('\\') == std::string::npos;
}

/// True when `existing` already holds this exact bake and every IR it names
/// is on disk.
bool isUpToDate(const ExistingIndex& existing, const fs::path& dir,
                std::uint64_t geometryFp, std::uint64_t paramsFp, int sampleRate,
                const std::vector<BakeProbe>& probes)
{
    if (!existing.valid || existing.version != kAcousticsIndexVersion ||
        !existing.hasParamsFingerprint ||
        existing.geometryFingerprint != geometryFp || existing.paramsFingerprint != paramsFp ||
        existing.sampleRate != sampleRate || existing.records.size() != probes.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < probes.size(); ++i)
    {
        const BakedProbeRecord& r = existing.records[i];
        // Not by id: entities get new ids each time the scene is loaded.
        if (r.position != probes[i].position ||
            r.influenceRadius != probes[i].influenceRadius || !isBareFileName(r.irFile))
        {
            return false;
        }
        std::error_code ec;
        if (!fs::is_regular_file(dir / r.irFile, ec))
        {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
unsigned long currentProcessId()
{
    return static_cast<unsigned long>(_getpid());
}
#else
unsigned long currentProcessId()
{
    return static_cast<unsigned long>(getpid());
}
#endif

/// "<pid>x<counter>": differs between any two bakes, in this process or
/// another, so two bakes of one scene never write the same file.
std::string uniqueBakeTag()
{
    static std::atomic<std::uint64_t> counter{ 0 };
    return std::to_string(currentProcessId()) + "x" + std::to_string(counter.fetch_add(1) + 1);
}

std::string irFileName(std::uint32_t probeId, std::uint64_t generation, const std::string& tag)
{
    return "probe_" + std::to_string(probeId) + "_g" + std::to_string(generation) + "_" + tag +
           ".wav";
}

/// Reads the bake generation from a probe IR's file name:
/// `probe_<id>_g<generation>[_<tag>].wav`, or 0 for the earlier
/// `probe_<id>.wav`. False for any other name.
bool parseIrGeneration(const std::string& name, std::uint64_t& generation)
{
    const std::string prefix = "probe_";
    const std::string suffix = ".wav";
    if (name.size() <= prefix.size() + suffix.size() || name.rfind(prefix, 0) != 0 ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0)
    {
        return false;
    }
    const std::string body = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    const auto isDigits = [](const std::string& s)
    {
        return !s.empty() && s.size() <= 18 &&
               std::all_of(s.begin(), s.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
    };
    const std::size_t g = body.find("_g");
    if (g == std::string::npos)
    {
        generation = 0;
        return isDigits(body);
    }
    const std::size_t tagStart = body.find('_', g + 2);
    const std::string genText = body.substr(g + 2, tagStart == std::string::npos ? std::string::npos
                                                                                  : tagStart - g - 2);
    if (!isDigits(body.substr(0, g)) || !isDigits(genText))
    {
        return false;
    }
    generation = std::stoull(genText);
    return true;
}

bool cancelRequested(const AcousticBakeProgress* progress)
{
    return progress != nullptr && progress->cancelRequested.load();
}

/// Write the probe index JSON next to the IR sidecars: to a temporary file in
/// the same folder (named by `tag`, so concurrent bakes never share it), then
/// renamed over the index, so a reader, or a process that crashes, sees either
/// the whole old index or the whole new one. Nothing is flushed to disk
/// first, so a power loss is not covered. A cancel seen just before the
/// rename stops it (`cancelled` set) and leaves the old index.
bool writeAcousticsIndex(const std::string& outputDir, int sampleRate,
                         std::uint64_t fingerprint, std::uint64_t paramsFingerprint,
                         std::uint64_t generation, const std::vector<BakedProbeRecord>& records,
                         const std::string& tag, const AcousticBakeProgress* progress,
                         bool& cancelled)
{
    json j;
    j["version"] = kAcousticsIndexVersion;
    j["sampleRate"] = sampleRate;
    j["geometryFingerprint"] = fingerprint;
    j["paramsFingerprint"] = paramsFingerprint;
    j["generation"] = generation;

    json arr = json::array();
    for (const BakedProbeRecord& r : records)
    {
        json p;
        p["id"] = r.id;
        p["position"] = { r.position.x, r.position.y, r.position.z };
        p["influenceRadius"] = r.influenceRadius;
        p["ir"] = r.irFile;
        p["roomVolumeM3"] = r.roomVolumeM3;
        p["rt60Seconds"] = r.rt60Seconds;
        p["wetGain"] = r.wetGain;
        arr.push_back(std::move(p));
    }
    j["probes"] = std::move(arr);

    const fs::path path = fs::path(outputDir) / kIndexFileName;
    const fs::path tmpPath =
        fs::path(outputDir) / (std::string(kIndexFileName) + "." + tag + ".tmp");
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            Logger::error("[AcousticBaker] cannot open index for write: " + tmpPath.string());
            return false;
        }
        out << j.dump(2) << '\n';
        out.close();
        if (out.fail())
        {
            Logger::error("[AcousticBaker] failed writing index: " + tmpPath.string());
            std::error_code ec;
            fs::remove(tmpPath, ec);
            return false;
        }
    }
    std::error_code ec;
    if (cancelRequested(progress))
    {
        cancelled = true;
        fs::remove(tmpPath, ec);
        return false;
    }
    fs::rename(tmpPath, path, ec);
    if (ec)
    {
        Logger::error("[AcousticBaker] cannot replace index " + path.string() + ": " + ec.message());
        fs::remove(tmpPath, ec);
        return false;
    }
    return true;
}

/// After a commit of `generation`: delete the probe IRs of older generations
/// the new index does not name. Files of this generation or a newer one are
/// left alone — they may belong to another bake still in flight.
void removeOlderGenerationIrs(const fs::path& dir, const std::vector<BakedProbeRecord>& records,
                              std::uint64_t generation)
{
    std::unordered_set<std::string> keep;
    for (const BakedProbeRecord& r : records)
    {
        keep.insert(r.irFile);
    }
    std::error_code ec;
    std::vector<fs::path> stale;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = it->path().filename().string();
        std::uint64_t fileGeneration = 0;
        if (parseIrGeneration(name, fileGeneration) && fileGeneration < generation &&
            keep.count(name) == 0)
        {
            stale.push_back(it->path());
        }
    }
    for (const fs::path& p : stale)
    {
        std::error_code removeEc;
        fs::remove(p, removeEc);  // Best effort: a leftover is never named by the index.
    }
}

/// The room a probe at the given position stands in. Called from any thread.
using RoomAtFn = std::function<RoomAcoustics(const glm::vec3&)>;

/// Fingerprint of where every triangle is. The merged facets do not tell: a
/// wall moved along its own plane, or a doorway cut in it elsewhere, leaves
/// them the same and changes the rooms.
std::uint64_t trianglesFingerprint(const std::vector<BakeTriangle>& tris)
{
    Fnv1a fnv;
    for (const BakeTriangle& t : tris)
    {
        for (const glm::vec3& v : { t.v0, t.v1, t.v2 })
        {
            fnv.mixFloat(v.x);
            fnv.mixFloat(v.y);
            fnv.mixFloat(v.z);
        }
    }
    return fnv.h;
}

/// The shared bake: up-to-date check, per-probe bake (across `jobs` when given,
/// else one after another on this thread), then the commit. `shapeFingerprint`
/// stands for whatever `roomAt` reads that the facets do not show.
AcousticBakeResult bakeFacetsAndWrite(const std::vector<ReflectingFacet>& facets,
                                      const RoomAtFn& roomAt,
                                      std::uint64_t shapeFingerprint,
                                      const std::vector<BakeProbe>& probes,
                                      const BakeParams& params,
                                      JobSystem* jobs,
                                      const std::string& outputDir,
                                      AcousticBakeProgress* progress,
                                      bool checkOnly)
{
    AcousticBakeResult result;
    result.facets = facets;

    std::vector<glm::vec3> probePositions;
    probePositions.reserve(probes.size());
    for (const BakeProbe& p : probes)
    {
        probePositions.push_back(p.position);
    }
    result.geometryFingerprint = geometryFingerprint(facets, probePositions) ^ shapeFingerprint;
    if (progress != nullptr)
    {
        progress->probesTotal.store(static_cast<int>(probes.size()));
    }

    if (probes.empty())
    {
        Logger::warning("[AcousticBaker] no acoustic probes in scene — nothing to bake");
        return result;  // ok stays false
    }

    const fs::path dir(outputDir);
    const int sampleRate = std::max(params.sampleRate, 1);
    const std::uint64_t paramsFp = bakeParamsFingerprint(params);
    const ExistingIndex existing = readExistingIndex(dir);
    if (isUpToDate(existing, dir, result.geometryFingerprint, paramsFp, sampleRate, probes))
    {
        result.ok = true;
        result.upToDate = true;
        result.probes = existing.records;
        if (progress != nullptr)
        {
            progress->probesDone.store(static_cast<int>(probes.size()));
        }
        if (!checkOnly)
        {
            Logger::info("[AcousticBaker] " + outputDir +
                         " already matches the scene — nothing to bake");
        }
        return result;
    }
    if (checkOnly)
    {
        return result;
    }

    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec)
    {
        Logger::error("[AcousticBaker] cannot create output dir '" + outputDir + "': " + ec.message());
        return result;
    }

    const auto bakeStart = std::chrono::steady_clock::now();
    std::vector<std::vector<float>> irs(probes.size());
    std::vector<RoomAcoustics> rooms(probes.size());
    const auto bakeProbe = [&](std::size_t i)
    {
        rooms[i] = roomAt(probes[i].position);
        irs[i] = bakeProbeIr(facets, probes[i].position, sabineRt60(rooms[i]), params);
    };
    if (jobs != nullptr)
    {
        // Pure per-probe bake across MT2 workers — probes are independent and
        // each worker writes a disjoint `irs[i]` and `rooms[i]`, so no synchronisation is needed.
        const JobHandle handle = jobs->parallelFor(
            static_cast<std::uint32_t>(probes.size()),
            [&](std::uint32_t begin, std::uint32_t end)
            {
                for (std::uint32_t i = begin; i < end; ++i)
                {
                    bakeProbe(i);
                }
            });
        jobs->wait(handle);
    }
    else
    {
        for (std::size_t i = 0; i < probes.size(); ++i)
        {
            if (cancelRequested(progress))
            {
                break;
            }
            bakeProbe(i);
            if (progress != nullptr)
            {
                const int done = progress->probesDone.fetch_add(1) + 1;
                if (progress->onProbeBaked)
                {
                    progress->onProbeBaked(done);
                }
            }
        }
    }
    if (cancelRequested(progress))
    {
        Logger::info("[AcousticBaker] bake cancelled; " + outputDir + " left as it was");
        result.cancelled = true;
        return result;
    }

    // Commit. The new generation's IR names (unique to this bake) are not in
    // the live index, so writing them cannot disturb it; the index rename
    // makes them live. A cancel seen up to that rename stops the commit.
    const std::uint64_t generation = existing.valid ? existing.generation + 1 : 1;
    const std::string tag = uniqueBakeTag();
    std::vector<BakedProbeRecord> records;
    records.reserve(probes.size());
    std::vector<fs::path> written;
    bool allOk = true;
    for (std::size_t i = 0; i < probes.size() && allOk; ++i)
    {
        const std::string fname = irFileName(probes[i].id, generation, tag);
        const fs::path path = dir / fname;
        written.push_back(path);
        allOk = writeIrWav(path.string(), irs[i], sampleRate);
        records.push_back({ probes[i].id, probes[i].position, probes[i].influenceRadius, fname,
                            rooms[i].volumeM3, sabineRt60(rooms[i]), roomWetGain(rooms[i]) });
    }
    if (allOk && cancelRequested(progress))
    {
        result.cancelled = true;
        allOk = false;
    }
    if (allOk)
    {
        bool cancelledAtCommit = false;
        allOk = writeAcousticsIndex(outputDir, sampleRate, result.geometryFingerprint, paramsFp,
                                    generation, records, tag, progress,
                                    cancelledAtCommit);
        result.cancelled = result.cancelled || cancelledAtCommit;
    }
    if (!allOk)
    {
        for (const fs::path& p : written)
        {
            fs::remove(p, ec);
        }
        if (result.cancelled)
        {
            Logger::info("[AcousticBaker] bake cancelled; " + outputDir + " left as it was");
        }
        else
        {
            Logger::error("[AcousticBaker] bake not written; " + outputDir +
                          " keeps its previous bake");
        }
        return result;
    }

    removeOlderGenerationIrs(dir, records, generation);
    for (const BakedProbeRecord& r : records)
    {
        Logger::info("[AcousticBaker] probe " + std::to_string(r.id) + ": room of "
                     + std::to_string(r.roomVolumeM3) + " m^3, rings for "
                     + std::to_string(r.rt60Seconds) + " s, wet gain " + std::to_string(r.wetGain));
    }
    result.probes = std::move(records);
    result.ok = true;
    Logger::info("[AcousticBaker] baked and wrote " + std::to_string(probes.size()) +
                 " probe IR(s) in " + std::to_string(millisecondsSince(bakeStart)) + " ms");
    return result;
}

/// Merge, then the shared bake with each probe's own room.
AcousticBakeResult bakeGathered(const AcousticBakeInputs& inputs,
                                const BakeParams& params,
                                JobSystem* jobs,
                                const std::string& outputDir,
                                AcousticBakeProgress* progress,
                                bool checkOnly)
{
    const auto mergeStart = std::chrono::steady_clock::now();
    const std::vector<ReflectingFacet> facets =
        mergeTrianglesToFacets(inputs.triangles, params.coplanarMergeToleranceDeg);
    Logger::info("[AcousticBaker] merged " + std::to_string(inputs.triangles.size()) +
                 " triangle(s) into " + std::to_string(facets.size()) + " facet(s) in " +
                 std::to_string(millisecondsSince(mergeStart)) + " ms");
    if (facets.empty())
    {
        Logger::warning("[AcousticBaker] no static geometry found — probes bake open-room IRs");
    }
    const RoomAtFn roomAt = [&inputs](const glm::vec3& probePos)
    { return estimateRoom(inputs.triangles, probePos); };
    return bakeFacetsAndWrite(facets, roomAt, trianglesFingerprint(inputs.triangles), inputs.probes,
                              params, jobs, outputDir, progress, checkOnly);
}

} // namespace

std::vector<ReflectingFacet> mergeTrianglesToFacets(const std::vector<BakeTriangle>& tris,
                                                    float mergeToleranceDeg)
{
    // Two planes are "the same" if their normals are aligned (or anti-aligned —
    // reflection is orientation-free) within the angle tolerance and their
    // offsets coincide within a small absolute epsilon.
    const float cosTol = std::cos(glm::radians(std::max(mergeToleranceDeg, 0.0f)));
    constexpr float kOffsetEps = 0.02f;  // metres — parallel walls stay distinct

    std::vector<ReflectingFacet> facets;
    for (const BakeTriangle& t : tris)
    {
        const TrianglePlane tp = planeOfTriangle(t);
        if (!tp.valid)
        {
            continue;
        }
        const glm::vec3 n(tp.plane);
        const float d = tp.plane.w;

        bool merged = false;
        for (ReflectingFacet& f : facets)
        {
            if (f.material != t.material)
            {
                continue;
            }
            const glm::vec3 fn(f.plane);
            const float dot = glm::dot(fn, n);
            if (std::abs(dot) < cosTol)
            {
                continue;  // normals too far apart
            }
            // Align this triangle's (n,d) to the facet's orientation before
            // comparing offsets (n and -n describe the same plane).
            const float alignedD = dot < 0.0f ? -d : d;
            if (std::abs(f.plane.w - alignedD) > kOffsetEps)
            {
                continue;  // parallel but offset — a different wall
            }
            f.area += tp.area;  // same surface — accumulate Sᵢ
            merged = true;
            break;
        }
        if (!merged)
        {
            facets.push_back({ tp.plane, tp.area, t.material });
        }
    }
    return facets;
}

std::uint64_t geometryFingerprint(const std::vector<ReflectingFacet>& facets,
                                  const std::vector<glm::vec3>& probePositions)
{
    Fnv1a fnv;
    for (const ReflectingFacet& f : facets)
    {
        fnv.mixFloat(f.plane.x);
        fnv.mixFloat(f.plane.y);
        fnv.mixFloat(f.plane.z);
        fnv.mixFloat(f.plane.w);
        fnv.mixFloat(f.area);
        const auto mat = static_cast<std::uint8_t>(f.material);
        fnv.mix(&mat, sizeof(mat));
    }
    for (const glm::vec3& p : probePositions)
    {
        fnv.mixFloat(p.x);
        fnv.mixFloat(p.y);
        fnv.mixFloat(p.z);
    }
    return fnv.h;
}

bool writeIrWav(const std::string& path, const std::vector<float>& ir, int sampleRate)
{
    drwav_data_format fmt{};
    fmt.container = drwav_container_riff;
    fmt.format = DR_WAVE_FORMAT_IEEE_FLOAT;
    fmt.channels = 1;
    fmt.sampleRate = static_cast<drwav_uint32>(std::max(sampleRate, 1));
    fmt.bitsPerSample = 32;

    drwav wav;
    if (!drwav_init_file_write(&wav, path.c_str(), &fmt, nullptr))
    {
        Logger::error("[AcousticBaker] cannot open IR for write: " + path);
        return false;
    }
    const auto frames = static_cast<drwav_uint64>(ir.size());
    const drwav_uint64 written = drwav_write_pcm_frames(&wav, frames, ir.data());
    drwav_uninit(&wav);
    if (written != frames)
    {
        Logger::error("[AcousticBaker] IR partial write (" + std::to_string(written) +
                      "/" + std::to_string(frames) + " frames): " + path);
        return false;
    }
    return true;
}

std::vector<BakeTriangle> extractStaticTriangles(const PhysicsWorld& world,
                                                 const std::vector<JPH::BodyID>& bodies,
                                                 int& outUntaggedCount)
{
    outUntaggedCount = 0;
    std::vector<BakeTriangle> tris;

    const JPH::BodyInterface& bi = world.getBodyInterface();
    for (const JPH::BodyID id : bodies)
    {
        if (id.IsInvalid())
        {
            continue;
        }
        const JPH::RefConst<JPH::Shape> shape = bi.GetShape(id);
        if (shape.GetPtr() == nullptr)
        {
            continue;
        }
        const SurfaceMaterial mat = world.getSurfaceMaterial(id);
        if (mat == SurfaceMaterial::Default)
        {
            ++outUntaggedCount;
        }

        // Jolt decodes triangles into world space given the body's COM
        // transform (unit scale — the shape already carries its own extents).
        JPH::Shape::GetTrianglesContext ctx;
        shape->GetTrianglesStart(ctx, JPH::AABox::sBiggest(),
                                 bi.GetCenterOfMassPosition(id), bi.GetRotation(id),
                                 JPH::Vec3::sReplicate(1.0f));

        constexpr int kBatch = 256;  // ≥ cGetTrianglesMinTrianglesRequested (32)
        std::array<JPH::Float3, static_cast<std::size_t>(kBatch) * 3> verts{};
        const auto toGlm = [](const JPH::Float3& f) { return glm::vec3(f.x, f.y, f.z); };
        for (;;)
        {
            const int got = shape->GetTrianglesNext(ctx, kBatch, verts.data(), nullptr);
            if (got <= 0)
            {
                break;
            }
            for (int t = 0; t < got; ++t)
            {
                const auto base = static_cast<std::size_t>(t) * 3;
                tris.push_back({ toGlm(verts[base]), toGlm(verts[base + 1]),
                                 toGlm(verts[base + 2]), mat });
            }
        }
    }
    return tris;
}

AcousticBakeResult bakeAndWrite(const std::vector<ReflectingFacet>& facets,
                                float roomVolumeM3,
                                const std::vector<BakeProbe>& probes,
                                const BakeParams& params,
                                JobSystem& jobs,
                                const std::string& outputDir)
{
    const RoomAcoustics room = roomOfFacets(roomVolumeM3, facets);
    return bakeFacetsAndWrite(facets, [room](const glm::vec3&) { return room; }, 0, probes, params,
                              &jobs, outputDir, nullptr, false);
}

AcousticBakeInputs gatherBakeInputs(Scene& scene, const PhysicsWorld& world)
{
    const auto start = std::chrono::steady_clock::now();
    std::vector<JPH::BodyID> bodies;
    AcousticBakeInputs inputs;
    scene.forEachEntity(
        [&](Entity& entity)
        {
            if (auto* rb = entity.getComponent<RigidBody>();
                rb != nullptr && rb->motionType == BodyMotionType::STATIC && rb->hasBody())
            {
                bodies.push_back(rb->getBodyId());
            }
            if (auto* probe = entity.getComponent<AcousticProbeComponent>(); probe != nullptr)
            {
                inputs.probes.push_back({ entity.getId(), entity.getWorldPosition(), probe->influenceRadius });
            }
        });

    int untagged = 0;
    inputs.triangles = extractStaticTriangles(world, bodies, untagged);
    if (untagged > 0)
    {
        Logger::warning("[AcousticBaker] " + std::to_string(untagged) +
                        " static body(ies) untagged (SurfaceMaterial::Default) — "
                        "tag architecture surfaces for accurate reverb");
    }
    Logger::info("[AcousticBaker] gathered " + std::to_string(inputs.triangles.size()) +
                 " triangle(s) from " + std::to_string(bodies.size()) + " static body(ies) and " +
                 std::to_string(inputs.probes.size()) + " probe(s) in " +
                 std::to_string(millisecondsSince(start)) + " ms");
    return inputs;
}

AcousticBakeResult bakeInputsAndWrite(const AcousticBakeInputs& inputs,
                                      const BakeParams& params,
                                      const std::string& outputDir,
                                      AcousticBakeProgress* progress,
                                      bool checkOnly)
{
    return bakeGathered(inputs, params, nullptr, outputDir, progress, checkOnly);
}

AcousticBakeResult bakeScene(Scene& scene,
                             PhysicsWorld& world,
                             JobSystem& jobs,
                             const std::string& outputDir,
                             const BakeParams& params)
{
    // Before the first frame (the CLI) no entity has its world position and no
    // RigidBody its Jolt body; the frame loop normally gives them both. As in
    // the editor's edit mode, so the bake starts no animation.
    scene.update(0.0f, /*isEditing=*/true);
    PhysicsSceneSync::step(scene, world);
    const AcousticBakeInputs inputs = gatherBakeInputs(scene, world);
    return bakeGathered(inputs, params, &jobs, outputDir, nullptr, false);
}

} // namespace Vestige
