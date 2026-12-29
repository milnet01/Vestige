// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_system.cpp
/// @brief FacialAnimationSystem implementation.
#include "systems/facial_animation_system.h"

#include "animation/facial_animation_component.h"
#include "animation/skeleton_animator.h"
#include "audio/audio_clip.h"
#include "audio/audio_source_component.h"
#include "core/engine.h"
#include "core/logger.h"
#include "renderer/camera.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/audio_system.h"
#include "utils/asset_path.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace Vestige
{

namespace
{

/// Beyond this angle from straight ahead the eyes give up on a target and look
/// forward, as a person would turn the head instead.
constexpr float kGazeGiveUpDegrees = 70.0f;

/// The first entity at or below @a root that draws a mesh with blend shapes.
Entity* findFaceMesh(Entity& root)
{
    const auto* renderer = root.getComponent<MeshRenderer>();
    if (renderer && renderer->getMesh() && !renderer->getMesh()->getMorphTargetNames().empty())
    {
        return &root;
    }
    for (const auto& child : root.getChildren())
    {
        if (Entity* found = findFaceMesh(*child))
        {
            return found;
        }
    }
    return nullptr;
}

/// The first entity named @a name at or below @a root.
const Entity* findByName(const Entity& root, const std::string& name)
{
    if (root.getName() == name)
    {
        return &root;
    }
    for (const auto& child : root.getChildren())
    {
        if (const Entity* found = findByName(*child, name))
        {
            return found;
        }
    }
    return nullptr;
}

/// The animator the renderer takes @a faceMesh's weights from: its own or the
/// nearest parent's (Scene::collectRenderData looks the same way).
SkeletonAnimator* findAnimator(Entity& faceMesh)
{
    for (Entity* entity = &faceMesh; entity; entity = entity->getParent())
    {
        if (auto* animator = entity->getComponent<SkeletonAnimator>())
        {
            return animator;
        }
    }
    return nullptr;
}

/// Gives @a animator one weight per blend shape, starting at the file's own.
void ensureWeights(SkeletonAnimator& animator, const Mesh& mesh)
{
    const size_t count = mesh.getMorphTargetNames().size();
    const std::uint64_t morphSet = mesh.getMorphSet();
    if (animator.getMorphWeights(morphSet).size() >= count)
    {
        return;
    }
    animator.setMorphTargetCount(static_cast<int>(count), morphSet);
    const auto& defaults = mesh.getMorphDefaultWeights();
    for (size_t i = 0; i < defaults.size(); ++i)
    {
        animator.setMorphWeight(static_cast<int>(i), defaults[i], morphSet);
    }
}

/// The meshes with blend shapes at or below @a root that take their weights from
/// @a animator, one for each set of weights.
void collectFaceMeshes(Entity& root, const SkeletonAnimator& animator,
                       std::vector<std::shared_ptr<Mesh>>& meshes)
{
    const auto* renderer = root.getComponent<MeshRenderer>();
    const std::shared_ptr<Mesh> mesh = renderer ? renderer->getMesh() : nullptr;
    if (mesh && !mesh->getMorphTargetNames().empty() && findAnimator(root) == &animator
        && std::none_of(meshes.begin(), meshes.end(), [&mesh](const std::shared_ptr<Mesh>& other)
                        { return other->getMorphSet() == mesh->getMorphSet(); }))
    {
        meshes.push_back(mesh);
    }
    for (const auto& child : root.getChildren())
    {
        collectFaceMeshes(*child, animator, meshes);
    }
}

/// How far @a jointName has moved the head from its rest pose, in the space of
/// @a skeleton's bone matrices; identity when there is no such joint.
glm::mat4 headMotion(const SkeletonAnimator& skeleton, const std::string& jointName)
{
    if (!jointName.empty() && skeleton.getSkeleton())
    {
        const int joint = skeleton.getSkeleton()->findJoint(jointName);
        const auto& bones = skeleton.getBoneMatrices();
        if (joint >= 0 && static_cast<size_t>(joint) < bones.size())
        {
            return bones[static_cast<size_t>(joint)];
        }
    }
    return glm::mat4(1.0f);
}

} // namespace

bool FacialAnimationSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    m_audio = engine.getSystemRegistry().getSystem<AudioSystem>();
    m_playbackGate.attach(engine.getEventBus());
    return true;
}

void FacialAnimationSystem::shutdown()
{
    m_playbackGate.detach();
    m_audio = nullptr;
    m_engine = nullptr;
    m_driven.clear();
    m_wasDriven.clear();
}

void FacialAnimationSystem::update(float deltaTime)
{
    if (m_engine == nullptr
        || (FacialAnimationComponent::liveCount() == 0 && m_driven.empty()))
    {
        return;
    }
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr)
    {
        return;
    }

    m_wasDriven.swap(m_driven);
    m_driven.clear();

    // One pointer to capture, so the std::function forEachEntity takes holds
    // it without allocating.
    struct Frame
    {
        FacialAnimationSystem& system;
        Scene& scene;
        float deltaTime;
    } frame{*this, *scene, deltaTime};
    scene->forEachEntity([&frame](Entity& entity)
    {
        auto* face = entity.getComponent<FacialAnimationComponent>();
        if (face && face->isEnabled() && entity.isActive())
        {
            frame.system.driveFace(frame.scene, entity, *face, frame.deltaTime);
        }
    });
    releaseFaces(*scene);
}

void FacialAnimationSystem::releaseFaces(Scene& scene)
{
    for (const DrivenFace& face : m_wasDriven)
    {
        const std::shared_ptr<Mesh> mesh = face.mesh.lock();
        const bool stillDriven = std::any_of(m_driven.begin(), m_driven.end(),
            [&face, &mesh](const DrivenFace& other)
            {
                return other.animatorEntity == face.animatorEntity && other.mesh.lock() == mesh;
            });
        Entity* entity = scene.findEntityById(face.animatorEntity);
        auto* animator = entity ? entity->getComponent<SkeletonAnimator>() : nullptr;
        if (stillDriven || !mesh || !animator)
        {
            continue;
        }
        const auto& names = mesh->getMorphTargetNames();
        const auto& defaults = mesh->getMorphDefaultWeights();  // empty when all are zero
        for (size_t i = 0; i < names.size(); ++i)
        {
            if (FacialAnimator::drivesShape(names[i]))
            {
                animator->setMorphWeight(static_cast<int>(i),
                                         i < defaults.size() ? defaults[i] : 0.0f,
                                         mesh->getMorphSet());
            }
        }
    }
}

void FacialAnimationSystem::mapParts(FacialAnimationComponent& face)
{
    const bool unchanged = std::equal(face.m_parts.begin(), face.m_parts.end(),
        m_faceMeshes.begin(), m_faceMeshes.end(),
        [](const FacialAnimationComponent::Part& part, const std::shared_ptr<Mesh>& mesh)
        { return part.mesh.lock() == mesh; });
    if (unchanged)
    {
        return;
    }
    face.m_parts.clear();
    std::vector<std::string> shapes;
    for (const std::shared_ptr<Mesh>& mesh : m_faceMeshes)
    {
        FacialAnimationComponent::Part part{mesh, {}};
        const auto& names = mesh->getMorphTargetNames();
        for (std::size_t i = 0; i < names.size(); ++i)
        {
            if (!FacialAnimator::drivesShape(names[i]))
            {
                continue;
            }
            const auto known = std::find(shapes.begin(), shapes.end(), names[i]);
            part.shapes.emplace_back(static_cast<int>(known - shapes.begin()),
                                     static_cast<int>(i));
            if (known == shapes.end())
            {
                shapes.push_back(names[i]);
            }
        }
        face.m_parts.push_back(std::move(part));
    }
    face.m_animator.mapBlendShapes(shapes);
    face.m_animator.setEmotionImmediate(face.expression);
}

void FacialAnimationSystem::showWeights(SkeletonAnimator& skeleton,
                                        const FacialAnimationComponent& face)
{
    const std::vector<float>& weights = face.m_animator.getWeights();
    for (std::size_t i = 0; i < face.m_parts.size(); ++i)
    {
        const std::shared_ptr<Mesh>& mesh = m_faceMeshes[i];
        ensureWeights(skeleton, *mesh);
        for (const auto& [inFace, inMesh] : face.m_parts[i].shapes)
        {
            skeleton.setMorphWeight(inMesh, weights[static_cast<std::size_t>(inFace)],
                                    mesh->getMorphSet());
        }
        m_driven.push_back({skeleton.getOwner()->getId(), mesh});
    }
}

void FacialAnimationSystem::driveFace(Scene& scene, Entity& entity,
                                      FacialAnimationComponent& face, float deltaTime)
{
    Entity* faceMesh = findFaceMesh(entity);
    if (faceMesh == nullptr)
    {
        face.m_parts.clear();
        return;
    }
    SkeletonAnimator* skeleton = findAnimator(*faceMesh);
    if (skeleton == nullptr)
    {
        // A model with blend shapes but no animated skeleton has none; without
        // it the renderer has nowhere to read weights from.
        skeleton = entity.addComponent<SkeletonAnimator>();
        skeleton->setWeightCarrier();
    }
    m_faceMeshes.clear();
    collectFaceMeshes(entity, *skeleton, m_faceMeshes);
    mapParts(face);
    FacialAnimator& animator = face.m_animator;

    const bool playing = m_playbackGate.playing();
    Emotion expression = face.expression;
    auto* lips = entity.getComponent<LipSyncComponent>();
    if (playing && lips && lips->isEnabled())
    {
        expression = driveMouth(entity, *lips, animator, deltaTime).value_or(expression);
    }
    else
    {
        animator.clearLipSync();
    }
    if (expression != animator.getTargetEmotion())
    {
        if (playing)
        {
            animator.setEmotion(expression, face.transitionSeconds);
        }
        else
        {
            animator.setEmotionImmediate(expression);
        }
    }
    animator.setEmotionIntensity(face.intensity);

    EyeController& eyes = animator.getEyeController();
    eyes.setBlinkEnabled(playing && face.blink);
    eyes.setBlinkInterval(face.blinkMinSeconds, face.blinkMaxSeconds);
    eyes.setSaccadeEnabled(playing && face.eyeJitter);
    eyes.clearGazeTarget();
    if (playing)
    {
        aimEyes(scene, entity, *faceMesh, *skeleton, face);
    }

    animator.update(deltaTime);
    showWeights(*skeleton, face);
    m_faceMeshes.clear();  // it keeps none alive
}

void FacialAnimationSystem::aimEyes(Scene& scene, const Entity& entity, const Entity& faceMesh,
                                    const SkeletonAnimator& skeleton,
                                    FacialAnimationComponent& face) const
{
    glm::vec3 target(0.0f);
    if (face.gaze == FacialAnimationComponent::GazeMode::CAMERA)
    {
        target = m_engine->getCamera().getPosition();
    }
    else if (face.gaze == FacialAnimationComponent::GazeMode::ENTITY)
    {
        const Entity* targetEntity = scene.getRoot()
            ? findByName(*scene.getRoot(), face.gazeTarget) : nullptr;
        if (targetEntity == nullptr)
        {
            return;
        }
        target = targetEntity->getWorldPosition();
    }
    else
    {
        return;
    }

    // Bone matrices work in the mesh's space, eyePosition is in the entity's:
    // go through the world to apply one to the other.
    glm::mat4 head = entity.getWorldMatrix();
    if (!face.headJoint.empty())
    {
        const glm::mat4 meshWorld = faceMesh.getWorldMatrix();
        head = meshWorld * headMotion(skeleton, face.headJoint) * glm::inverse(meshWorld) * head;
    }

    const glm::vec3 local(glm::inverse(head) * glm::vec4(target, 1.0f));
    const glm::vec3 toTarget = local - face.eyePosition;
    const float distance = glm::length(toTarget);
    if (!std::isfinite(distance) || distance < 1e-4f
        || toTarget.z < distance * std::cos(glm::radians(kGazeGiveUpDegrees)))
    {
        return;
    }
    // The model faces +Z; EyeController's forward is -Z. Half a turn about Y.
    face.m_animator.getEyeController().setGazeTarget(
        glm::vec3(-toTarget.x, toTarget.y, -toTarget.z));
}

std::optional<Emotion> FacialAnimationSystem::driveMouth(Entity& entity, LipSyncComponent& lips,
                                                         FacialAnimator& face, float deltaTime)
{
    std::optional<Emotion> expression;
    face.setLipSyncAlpha(lips.strength);
    LipSyncPlayer& player = lips.m_player;
    player.setSmoothing(lips.smoothing);
    player.setFacialAnimator(&face);
    if (lips.source == LipSyncComponent::Source::LOUDNESS)
    {
        player.enableAmplitudeMode();
        followLoudness(entity, lips, deltaTime);
    }
    else
    {
        player.disableAmplitudeMode();
        expression = playTrack(entity, lips, deltaTime);
    }
    player.setFacialAnimator(nullptr);
    return expression;
}

void FacialAnimationSystem::ensureTrack(LipSyncComponent& lips) const
{
    if (lips.trackPath == lips.m_loadedTrack)
    {
        return;
    }
    // Noted even when it fails to load, so a bad path is not tried every frame.
    lips.m_loadedTrack = lips.trackPath;
    lips.m_ownClockStarted = false;
    lips.m_player.clearTrack();
    if (!lips.trackPath.empty())
    {
        lips.m_player.loadTrack(
            AssetPath::resolve(m_engine->getAssetPath(), lips.trackPath).string());
    }
}

std::optional<Emotion> FacialAnimationSystem::playTrack(Entity& entity, LipSyncComponent& lips,
                                                        float deltaTime)
{
    LipSyncPlayer& player = lips.m_player;
    ensureTrack(lips);
    if (player.getTrack() == nullptr)
    {
        player.relax(deltaTime);
        return std::nullopt;
    }

    const auto* sound = entity.getComponent<AudioSourceComponent>();
    if (sound && m_audio && m_audio->isAvailable())
    {
        const std::optional<float> seconds = m_audio->playbackSeconds(entity.getId());
        if (!seconds)
        {
            player.relax(deltaTime);
            return std::nullopt;
        }
        player.updateAt(*seconds, deltaTime);
        return player.trackExpression();
    }

    // No sound to follow, or no sound device to play it: the track runs by
    // itself, when the sound would have.
    player.setLooping(sound ? sound->loop : lips.loop);
    if (!lips.m_ownClockStarted && (!sound || sound->autoPlay))
    {
        lips.m_ownClockStarted = true;
        player.play();
    }
    player.update(deltaTime);
    if (player.getState() != LipSyncState::PLAYING)
    {
        player.relax(deltaTime);
        return std::nullopt;
    }
    return player.trackExpression();
}

void FacialAnimationSystem::followLoudness(Entity& entity, LipSyncComponent& lips, float deltaTime)
{
    LipSyncPlayer& player = lips.m_player;
    const auto* sound = entity.getComponent<AudioSourceComponent>();
    if (sound == nullptr)
    {
        // Samples come from player().pushAudioSamples(), if from anywhere.
        player.play();
        player.update(deltaTime);
        return;
    }

    requestSamples(lips, sound->clipPath);
    const std::optional<float> seconds =
        m_audio ? m_audio->playbackSeconds(entity.getId()) : std::nullopt;
    const auto& clip = lips.m_decoded;
    if (!seconds || !clip || !clip->ready.load(std::memory_order_acquire) || clip->mono.empty())
    {
        player.relax(deltaTime);
        return;
    }

    const size_t end = std::min(clip->mono.size(),
        static_cast<size_t>(std::max(*seconds, 0.0f) * static_cast<float>(clip->sampleRate)));
    const size_t begin = end - std::min(end, LOUDNESS_WINDOW);
    for (size_t i = begin; i < end; ++i)
    {
        m_window[i - begin] = static_cast<float>(clip->mono[i]) / 32768.0f;
    }
    player.feedAudioSamples(m_window.data(), end - begin, clip->sampleRate);
    player.play();
    player.update(deltaTime);
}

void FacialAnimationSystem::requestSamples(LipSyncComponent& lips, const std::string& clipPath)
{
    if (clipPath == lips.m_decodedPath)
    {
        return;
    }
    lips.m_decodedPath = clipPath;
    lips.m_decoded.reset();
    if (clipPath.empty() || m_audio == nullptr)
    {
        return;
    }
    const std::string safePath = m_audio->getAudioEngine().resolveSandboxedPath(clipPath);
    if (safePath.empty())
    {
        return;
    }

    // The worker holds only the shared samples and the path, so the entity or
    // this system may go away meanwhile.
    auto decoded = std::make_shared<LipSyncComponent::DecodedClip>();
    lips.m_decoded = decoded;
    m_engine->getJobSystem().submitBackground([decoded, safePath]()
    {
        if (const std::optional<AudioClip> clip = AudioClip::loadFromFile(safePath))
        {
            const size_t channels = std::max<size_t>(clip->getChannels(), 1);
            const std::vector<int16_t>& samples = clip->getSamples();
            decoded->mono.resize(samples.size() / channels);
            for (size_t frame = 0; frame < decoded->mono.size(); ++frame)
            {
                int sum = 0;
                for (size_t c = 0; c < channels; ++c)
                {
                    sum += samples[frame * channels + c];
                }
                decoded->mono[frame] = static_cast<int16_t>(sum / static_cast<int>(channels));
            }
            decoded->sampleRate = static_cast<int>(clip->getSampleRate());
        }
        decoded->ready.store(true, std::memory_order_release);
    });
}

} // namespace Vestige
