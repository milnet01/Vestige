// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_lip_sync_player.cpp
/// @brief Unit tests for LipSyncPlayer track loading, playback, amplitude mode and expression cues.
#include "animation/lip_sync.h"
#include "animation/facial_animation.h"
#include "animation/facial_presets.h"
#include "animation/skeleton_animator.h"
#include "animation/viseme_map.h"
#include "core/logger.h"
#include "alloc_counter.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>

// M_PI is not standard C++ and is absent on MSVC; define it portably (no-op
// where <cmath> already provides it).
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using namespace Vestige;

// Wire `animator` + `skelAnimator` for the 13 ARKit shapes used by the
// LipSyncPlayer / LipSyncAmplitude fixtures. Returns the shape count.
static int setupLipSyncPipeline(FacialAnimator& animator, SkeletonAnimator& skelAnimator)
{
    animator.setAnimator(&skelAnimator);

    std::vector<std::string> shapes = {
        "jawOpen", "mouthClose", "mouthPressLeft", "mouthPressRight",
        "mouthStretchLeft", "mouthStretchRight",
        "mouthLowerDownLeft", "mouthLowerDownRight",
        "mouthFunnel", "mouthPucker",
        "mouthUpperUpLeft", "mouthUpperUpRight",
        "tongueOut"
    };
    animator.mapBlendShapes(shapes);
    skelAnimator.setMorphTargetCount(static_cast<int>(shapes.size()));
    return static_cast<int>(shapes.size());
}

class LipSyncTrackTest : public ::testing::Test
{
protected:
    LipSyncPlayer player;

    static constexpr const char* SAMPLE_JSON = R"({
        "metadata": {
            "soundFile": "test.wav",
            "duration": 1.5
        },
        "mouthCues": [
            {"start": 0.00, "end": 0.05, "value": "X"},
            {"start": 0.05, "end": 0.27, "value": "D"},
            {"start": 0.27, "end": 0.31, "value": "C"},
            {"start": 0.31, "end": 0.43, "value": "B"},
            {"start": 0.43, "end": 0.50, "value": "F"},
            {"start": 0.50, "end": 0.80, "value": "C"},
            {"start": 0.80, "end": 1.00, "value": "A"},
            {"start": 1.00, "end": 1.50, "value": "X"}
        ]
    })";

    static constexpr const char* SAMPLE_TSV =
        "0.00\tX\n"
        "0.05\tD\n"
        "0.27\tC\n"
        "0.31\tB\n"
        "0.43\tF\n"
        "0.50\tC\n"
        "0.80\tA\n"
        "1.00\tX\n";
};

class LipSyncPlayerTest : public ::testing::Test
{
protected:
    LipSyncPlayer player;
    FacialAnimator animator;
    SkeletonAnimator skelAnimator;

    void SetUp() override
    {
        setupLipSyncPipeline(animator, skelAnimator);

        player.setFacialAnimator(&animator);

        // Load sample track
        player.loadTrackFromString(R"({
            "mouthCues": [
                {"start": 0.0, "end": 0.5, "value": "X"},
                {"start": 0.5, "end": 1.0, "value": "D"},
                {"start": 1.0, "end": 1.5, "value": "A"},
                {"start": 1.5, "end": 2.0, "value": "X"}
            ]
        })");
    }
};

class LipSyncAmplitudeTest : public ::testing::Test
{
protected:
    LipSyncPlayer player;
    FacialAnimator animator;
    SkeletonAnimator skelAnimator;

    void SetUp() override
    {
        setupLipSyncPipeline(animator, skelAnimator);

        player.setFacialAnimator(&animator);
        player.enableAmplitudeMode();
    }
};

TEST_F(LipSyncTrackTest, LoadJSON)
{
    ASSERT_TRUE(player.loadTrackFromString(SAMPLE_JSON));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 8u);
    EXPECT_FLOAT_EQ(track->duration, 1.5f);
    EXPECT_EQ(track->soundFile, "test.wav");
}

TEST_F(LipSyncTrackTest, JSONCueValues)
{
    player.loadTrackFromString(SAMPLE_JSON);
    const auto* track = player.getTrack();

    EXPECT_EQ(track->cues[0].viseme, Viseme::X);
    EXPECT_FLOAT_EQ(track->cues[0].start, 0.0f);
    EXPECT_FLOAT_EQ(track->cues[0].end, 0.05f);

    EXPECT_EQ(track->cues[1].viseme, Viseme::D);
    EXPECT_FLOAT_EQ(track->cues[1].start, 0.05f);

    EXPECT_EQ(track->cues[6].viseme, Viseme::A);
}

TEST_F(LipSyncTrackTest, LoadTSV)
{
    ASSERT_TRUE(player.loadTrackFromTSV(SAMPLE_TSV));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 8u);
    EXPECT_GT(track->duration, 1.0f);
}

TEST_F(LipSyncTrackTest, TSVCueValues)
{
    player.loadTrackFromTSV(SAMPLE_TSV);
    const auto* track = player.getTrack();

    EXPECT_EQ(track->cues[0].viseme, Viseme::X);
    EXPECT_FLOAT_EQ(track->cues[0].start, 0.0f);
    EXPECT_FLOAT_EQ(track->cues[0].end, 0.05f);

    EXPECT_EQ(track->cues[1].viseme, Viseme::D);
}

// A reload that fails leaves the track that was loaded untouched.
TEST_F(LipSyncTrackTest, FailedReloadKeepsTheLoadedTrack)
{
    ASSERT_TRUE(player.loadTrackFromString(SAMPLE_JSON));

    // Parses, but has no mouthCues.
    EXPECT_FALSE(player.loadTrackFromString(R"({"metadata": {"duration": 9.0}})"));
    // Fails part-way through the cues.
    EXPECT_FALSE(player.loadTrackFromString(R"({"mouthCues": [
        {"start": 0.0, "end": 1.0, "value": "A"},
        {"start": "bad"}
    ]})"));

    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 8u);
    EXPECT_FLOAT_EQ(track->duration, 1.5f);
    EXPECT_EQ(track->soundFile, "test.wav");
}

TEST_F(LipSyncTrackTest, InvalidJSONFails)
{
    EXPECT_FALSE(player.loadTrackFromString("not json"));

    Logger::clearEntries();
    EXPECT_FALSE(player.loadTrackFromString("{\n  \"mouthCues\": [}\n"));
    const auto& entries = Logger::getEntries();
    EXPECT_TRUE(std::any_of(entries.begin(), entries.end(), [](const LogEntry& entry)
    {
        return entry.message.find("line 2") != std::string::npos;
    })) << "the log says where the mistake is";
}

TEST_F(LipSyncTrackTest, MissingMouthCuesFails)
{
    EXPECT_FALSE(player.loadTrackFromString(R"({"metadata": {}})"));
}

TEST_F(LipSyncTrackTest, EmptyTSVFails)
{
    EXPECT_FALSE(player.loadTrackFromTSV(""));
}

TEST_F(LipSyncTrackTest, TSVBlankRowsAreSkipped_CV13)
{
    // Blank lines between cues are tolerated (skipped), not treated as
    // parse errors — the surrounding valid cues still load.
    ASSERT_TRUE(player.loadTrackFromTSV("0.00\tX\n\n0.50\tD\n\n"));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 2u);
}

TEST_F(LipSyncTrackTest, TSVNonNumericTimestampRowsAreSkipped_CV13)
{
    // A row whose first column is not a number fails the `>> time`
    // extraction and is dropped; a bad row between two good rows leaves 2.
    ASSERT_TRUE(player.loadTrackFromTSV("0.00\tX\nNOT_A_TIME\tD\n0.50\tF\n"));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 2u);

    // A TSV with no numeric rows at all yields zero cues → load fails.
    EXPECT_FALSE(player.loadTrackFromTSV("alpha\tX\nbeta\tD\n"));
}

TEST_F(LipSyncTrackTest, TSVNegativeTimesAreAcceptedPermissively_CV13)
{
    // The parser does NOT validate the sign of the timestamp — a negative
    // start time passes through unchanged. Pins the current (permissive)
    // behaviour: Rhubarb never emits negatives, but a hand-edited file
    // could. Flip to EXPECT_FALSE if non-negative validation is ever added.
    ASSERT_TRUE(player.loadTrackFromTSV("-1.00\tX\n0.50\tD\n"));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    ASSERT_EQ(track->cues.size(), 2u);
    EXPECT_FLOAT_EQ(track->cues[0].start, -1.0f);
}

// C-231 — a TSV reload that fails leaves the loaded track untouched.
TEST_F(LipSyncTrackTest, FailedTSVReloadKeepsTheLoadedTrack_C231)
{
    ASSERT_TRUE(player.loadTrackFromString(SAMPLE_JSON));
    EXPECT_FALSE(player.loadTrackFromTSV("# a comment and no cues\n"));

    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    EXPECT_EQ(track->cues.size(), 8u);
    EXPECT_FLOAT_EQ(track->duration, 1.5f);
    EXPECT_EQ(track->soundFile, "test.wav");
}

// C-231 — TSV rows out of time order are sorted before each cue's end is set,
// as findCueAtTime's binary search needs.
TEST_F(LipSyncTrackTest, UnsortedTSVIsSorted_C231)
{
    ASSERT_TRUE(player.loadTrackFromTSV("0.50\tD\n0.00\tA\n0.80\tX\n"));
    const auto* track = player.getTrack();
    ASSERT_NE(track, nullptr);
    ASSERT_EQ(track->cues.size(), 3u);
    EXPECT_EQ(track->cues[0].viseme, Viseme::A);
    EXPECT_FLOAT_EQ(track->cues[0].start, 0.0f);
    EXPECT_FLOAT_EQ(track->cues[0].end, 0.5f);
    EXPECT_EQ(track->cues[1].viseme, Viseme::D);
    EXPECT_FLOAT_EQ(track->cues[1].end, 0.8f);
    EXPECT_EQ(track->cues[2].viseme, Viseme::X);
}

TEST_F(LipSyncTrackTest, NoTrackReturnsNull)
{
    EXPECT_EQ(player.getTrack(), nullptr);
}

TEST_F(LipSyncPlayerTest, InitialState)
{
    EXPECT_EQ(player.getState(), LipSyncState::STOPPED);
    EXPECT_FLOAT_EQ(player.getTime(), 0.0f);
    EXPECT_FALSE(player.isLooping());
    EXPECT_FALSE(player.isAmplitudeMode());
}

TEST_F(LipSyncPlayerTest, PlayPauseStop)
{
    player.play();
    EXPECT_EQ(player.getState(), LipSyncState::PLAYING);

    player.pause();
    EXPECT_EQ(player.getState(), LipSyncState::PAUSED);

    player.play();
    EXPECT_EQ(player.getState(), LipSyncState::PLAYING);

    player.stop();
    EXPECT_EQ(player.getState(), LipSyncState::STOPPED);
    EXPECT_FLOAT_EQ(player.getTime(), 0.0f);
}

TEST_F(LipSyncPlayerTest, TimeAdvances)
{
    player.play();
    player.update(0.1f);
    EXPECT_NEAR(player.getTime(), 0.1f, 0.001f);

    player.update(0.2f);
    EXPECT_NEAR(player.getTime(), 0.3f, 0.001f);
}

TEST_F(LipSyncPlayerTest, PauseStopsTimeAdvance)
{
    player.play();
    player.update(0.1f);
    float t = player.getTime();

    player.pause();
    player.update(0.5f);
    EXPECT_FLOAT_EQ(player.getTime(), t);
}

TEST_F(LipSyncPlayerTest, StopsAtEnd)
{
    player.play();
    player.update(3.0f);  // Past the 2.0s track duration
    EXPECT_EQ(player.getState(), LipSyncState::STOPPED);
}

TEST_F(LipSyncPlayerTest, LoopsAtEnd)
{
    player.setLooping(true);
    player.play();
    player.update(2.5f);  // Past the 2.0s track
    EXPECT_EQ(player.getState(), LipSyncState::PLAYING);
    EXPECT_LT(player.getTime(), 2.0f);  // Should have wrapped
}

TEST_F(LipSyncPlayerTest, SetTime)
{
    player.setTime(0.75f);
    EXPECT_FLOAT_EQ(player.getTime(), 0.75f);
}

TEST_F(LipSyncPlayerTest, SmoothingDefault)
{
    EXPECT_NEAR(player.getSmoothing(), 0.15f, 0.001f);
}

TEST_F(LipSyncPlayerTest, SmoothingClamped)
{
    player.setSmoothing(2.0f);
    EXPECT_FLOAT_EQ(player.getSmoothing(), 1.0f);

    player.setSmoothing(-1.0f);
    EXPECT_FLOAT_EQ(player.getSmoothing(), 0.0f);
}

TEST_F(LipSyncPlayerTest, WeightsAppliedDuringWideOpenCue)
{
    // Set high smoothing for instant response
    player.setSmoothing(1.0f);
    player.setTime(0.6f);  // Middle of D (wide open) cue
    player.play();
    player.update(0.01f);
    animator.update(0.01f);

    // jawOpen should have been set (D viseme has jawOpen = 0.7)
    const auto& weights = skelAnimator.getMorphWeights();
    // Index 0 is jawOpen in our shape list
    EXPECT_GT(weights[0], 0.3f) << "jawOpen should be > 0.3 during D viseme";
}

TEST_F(LipSyncPlayerTest, WeightsAppliedDuringClosedCue)
{
    player.setSmoothing(1.0f);
    player.setTime(1.1f);  // Middle of A (closed) cue
    player.play();
    player.update(0.01f);
    animator.update(0.01f);

    // mouthClose should have been set (A viseme has mouthClose = 0.8)
    const auto& weights = skelAnimator.getMorphWeights();
    // Index 1 is mouthClose in our shape list
    EXPECT_GT(weights[1], 0.3f) << "mouthClose should be > 0.3 during A viseme";
}

// 3D_E-1217 / 3D_E-1235 — track playback allocates nothing per frame after
// warm-up, across cue changes and the loop point.
TEST_F(LipSyncPlayerTest, TrackPlaybackAllocatesNothingAfterWarmUp_1217_1235)
{
    const float dt = 1.0f / 60.0f;
    player.setLooping(true);
    player.play();
    for (int frame = 0; frame < 120; ++frame)  // warm-up: one pass of the 2 s track
    {
        player.update(dt);
        animator.update(dt);
    }

    Vestige::Test::AllocationCounter allocations;
    for (int frame = 0; frame < 240; ++frame)
    {
        player.update(dt);
        animator.update(dt);
    }
    EXPECT_EQ(allocations.count(), 0u);
}

TEST_F(LipSyncPlayerTest, RestCueProducesMinimalWeights)
{
    player.setSmoothing(1.0f);
    player.setTime(0.1f);  // Middle of X (rest) cue
    player.play();
    player.update(0.01f);
    animator.update(0.01f);

    // All weights should be near zero for rest viseme
    const auto& weights = skelAnimator.getMorphWeights();
    for (size_t i = 0; i < weights.size(); ++i)
    {
        EXPECT_LT(weights[i], 0.05f) << "Weight " << i << " should be near zero during rest";
    }
}

TEST_F(LipSyncAmplitudeTest, AmplitudeModeEnabled)
{
    EXPECT_TRUE(player.isAmplitudeMode());
}

TEST_F(LipSyncAmplitudeTest, DisableAmplitudeMode)
{
    player.disableAmplitudeMode();
    EXPECT_FALSE(player.isAmplitudeMode());
}

TEST_F(LipSyncAmplitudeTest, SilenceProducesNoWeight)
{
    player.setSmoothing(1.0f);
    std::vector<float> silence(1024, 0.0f);
    player.feedAudioSamples(silence.data(), silence.size(), 44100);
    player.play();
    player.update(0.016f);
    animator.update(0.016f);

    const auto& weights = skelAnimator.getMorphWeights();
    for (size_t i = 0; i < weights.size(); ++i)
    {
        EXPECT_LT(weights[i], 0.05f);
    }
}

TEST_F(LipSyncAmplitudeTest, LoudSignalProducesMouthMovement)
{
    player.setSmoothing(1.0f);
    // Generate a loud 440 Hz sine wave
    std::vector<float> loud(1024);
    for (size_t i = 0; i < loud.size(); ++i)
    {
        loud[i] = 0.8f * std::sin(2.0f * static_cast<float>(M_PI) * 440.0f *
                                   static_cast<float>(i) / 44100.0f);
    }
    player.feedAudioSamples(loud.data(), loud.size(), 44100);
    player.play();
    player.update(0.016f);
    animator.update(0.016f);

    // At least one mouth weight should be non-zero
    const auto& weights = skelAnimator.getMorphWeights();
    float maxWeight = 0.0f;
    for (float w : weights)
    {
        maxWeight = std::max(maxWeight, w);
    }
    EXPECT_GT(maxWeight, 0.05f) << "Loud audio should produce some mouth movement";
}

// C-459 — amplitude mode opens the mouth by the analyzer's jaw weight, a
// smoothstep of the level from the silence threshold to 0.3, not rms / 0.3.
TEST_F(LipSyncAmplitudeTest, MouthOpensByTheJawWeightSmoothstep_C459)
{
    player.setSmoothing(1.0f);
    animator.setLipSyncAlpha(1.0f);
    std::vector<float> quiet(256, 0.06f);  // RMS 0.06; too short for the FFT
    player.feedAudioSamples(quiet.data(), quiet.size(), 44100);
    ASSERT_EQ(player.getAnalyzer().getEstimatedViseme(), Viseme::C);

    player.play();
    player.update(1.0f / 60.0f);
    animator.update(1.0f / 60.0f);

    float cJaw = 0.0f;
    for (const auto& entry : VisemeMap::get(Viseme::C).entries)
    {
        if (std::string(entry.shapeName) == BlendShape::JAW_OPEN)
        {
            cJaw = entry.weight;
        }
    }
    const float jawScale = player.getAnalyzer().getJawOpenWeight();
    EXPECT_NEAR(skelAnimator.getMorphWeights()[0], cJaw * jawScale, 1e-4f);  // jawOpen
}

// R-14-41 — amplitude mode follows play(), pause() and stop() like track mode.
TEST_F(LipSyncAmplitudeTest, MouthMovesOnlyWhilePlaying_R1441)
{
    player.setSmoothing(1.0f);
    const float dt = 1.0f / 60.0f;
    std::vector<float> loud(1024, 0.5f);
    player.feedAudioSamples(loud.data(), loud.size(), 44100);

    player.update(dt);  // stopped
    animator.update(dt);
    EXPECT_FLOAT_EQ(skelAnimator.getMorphWeights()[0], 0.0f) << "a stopped player moved the jaw";

    player.play();
    player.update(dt);
    animator.update(dt);
    const float jawWhilePlaying = skelAnimator.getMorphWeights()[0];
    ASSERT_GT(jawWhilePlaying, 0.05f);

    player.pause();
    std::vector<float> silence(1024, 0.0f);
    player.feedAudioSamples(silence.data(), silence.size(), 44100);
    player.update(dt);
    animator.update(dt);
    EXPECT_FLOAT_EQ(skelAnimator.getMorphWeights()[0], jawWhilePlaying)
        << "a paused player should hold the mouth where it was";
}

// 3D_E-1217 / 3D_E-1237 — analysing a block and applying it allocates nothing
// per frame after warm-up.
TEST_F(LipSyncAmplitudeTest, AmplitudeModeAllocatesNothingAfterWarmUp_1217_1237)
{
    std::vector<float> block(1024);
    const auto fill = [&block](int frame)
    {
        const float amplitude = (frame % 7 == 0) ? 0.0f : 0.1f * static_cast<float>(frame % 5);
        const float frequency = 200.0f + static_cast<float>((frame * 37) % 3000);
        for (size_t i = 0; i < block.size(); ++i)
        {
            block[i] = amplitude * std::sin(2.0f * static_cast<float>(M_PI) * frequency *
                                            static_cast<float>(i) / 44100.0f);
        }
    };
    const float dt = 1.0f / 60.0f;
    player.play();
    for (int frame = 0; frame < 10; ++frame)  // warm-up
    {
        fill(frame);
        player.feedAudioSamples(block.data(), block.size(), 44100);
        player.update(dt);
        animator.update(dt);
    }

    Vestige::Test::AllocationCounter allocations;
    for (int frame = 10; frame < 310; ++frame)
    {
        fill(frame);
        player.feedAudioSamples(block.data(), block.size(), 44100);
        player.update(dt);
        animator.update(dt);
    }
    EXPECT_EQ(allocations.count(), 0u);
}

TEST_F(LipSyncAmplitudeTest, AnalyzerAccessible)
{
    const auto& analyzer = player.getAnalyzer();
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);  // No samples fed yet
}

TEST(LipSyncExpressionCues, HoldUntilTheNextAndEndWithTheTrack_1250)
{
    LipSyncPlayer player;
    ASSERT_TRUE(player.loadTrackFromString(R"({
        "mouthCues": [{"start": 0.0, "end": 3.0, "value": "D"}],
        "expressionCues": [{"start": 2.0, "value": "Sad"}, {"start": 1.0, "value": "Happy"}]
    })"));
    const auto at = [&player](float time)
    {
        player.setTime(time);
        return player.trackExpression();
    };
    EXPECT_FALSE(at(0.5f).has_value());
    EXPECT_EQ(at(1.5f), Emotion::HAPPY);
    EXPECT_EQ(at(2.5f), Emotion::SAD);
    EXPECT_FALSE(at(3.0f).has_value());

    EXPECT_FALSE(player.loadTrackFromString(R"({
        "mouthCues": [], "expressionCues": [{"start": 0.0, "value": "Smug"}]
    })")) << "an unknown expression must be reported, not ignored";
    EXPECT_FALSE(player.loadTrackFromString(R"({"mouthCues": [], "expressionCues": [7]})"));
}

// 3D_E-0874 — the mouth closes the same share of the gap to its target in
// the same time at 30 FPS as at 60 FPS. It used to close a fixed share per
// update, so a slow frame rate gave a slow mouth.
TEST(LipSyncSmoothingRate, SameMouthAfterSameTimeAtAnyFrameRate_0874)
{
    const auto jawAfter = [](int updates, float deltaTime)
    {
        LipSyncPlayer player;
        FacialAnimator animator;
        SkeletonAnimator skelAnimator;
        setupLipSyncPipeline(animator, skelAnimator);
        player.setFacialAnimator(&animator);
        player.loadTrackFromString(R"({
            "mouthCues": [ {"start": 0.0, "end": 2.0, "value": "D"} ]
        })");
        player.play();
        for (int i = 0; i < updates; ++i)
        {
            player.update(deltaTime);
        }
        animator.update(deltaTime);
        return skelAnimator.getMorphWeights()[0];  // jawOpen
    };

    const float at60 = jawAfter(6, 1.0f / 60.0f);
    const float at30 = jawAfter(3, 1.0f / 30.0f);
    ASSERT_GT(at60, 0.05f) << "the D mouth shape did not open the jaw";
    EXPECT_NEAR(at30, at60, 0.002f);
}
