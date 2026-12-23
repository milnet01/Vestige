// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file breakable_component.cpp
/// @brief BreakableComponent implementation.
#include "physics/breakable_component.h"

#include "core/job_system.h"
#include "core/logger.h"
#include "physics/rigid_body.h"
#include "renderer/mesh.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>
#include <utility>

namespace Vestige
{

std::atomic<int> BreakableComponent::s_liveCount{0};

namespace
{

const char* statusProblem(FractureStatus status)
{
    switch (status)
    {
    case FractureStatus::NotPrepared:
    case FractureStatus::Preparing:
        return "Cutting the pieces...";
    case FractureStatus::Ready:
        return nullptr;
    case FractureStatus::NoMesh:
        return "Will not break: it has no mesh. Add Breakable to an object with a mesh.";
    case FractureStatus::TooManyTriangles:
        return "Will not break: the mesh has too many triangles to cut. Use a simpler mesh.";
    case FractureStatus::NotConvex:
        return "Will not break: the mesh is not convex (it has a dent, a hole or separate "
               "parts). Use a box, cylinder, sphere, cone or wedge.";
    case FractureStatus::TooThin:
        return "Will not break: the mesh is flat or too thin to cut.";
    }
    return nullptr;
}

std::shared_ptr<Mesh> uploadMesh(const std::vector<Vertex>& vertices,
                                 const std::vector<std::uint32_t>& indices)
{
    if (indices.empty())
    {
        return nullptr;
    }
    auto mesh = std::make_shared<Mesh>();
    mesh->upload(vertices, indices);
    return mesh;
}

} // namespace

BreakableComponent::BreakableComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

BreakableComponent::~BreakableComponent()
{
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

std::unique_ptr<Component> BreakableComponent::clone() const
{
    auto copy = std::make_unique<BreakableComponent>();
    copy->breakImpulse = breakImpulse;
    copy->fragmentCount = fragmentCount;
    copy->fragmentLifetime = fragmentLifetime;
    copy->fragmentMassDensity = fragmentMassDensity;
    copy->insideMaterial = insideMaterial;
    // A copy of a broken object is broken too: its mesh and body are off.
    copy->m_fractured = m_fractured;
    copy->setEnabled(isEnabled());
    return copy;
}

bool BreakableComponent::Recipe::matches(const Recipe& other) const
{
    if (meshContentId != other.meshContentId || pieceCount != other.pieceCount
        || separateInside != other.separateInside)
    {
        return false;
    }
    // A tumbling body's matrix carries rounding, so compare with a tolerance.
    float largest = 0.0f;
    float difference = 0.0f;
    for (int c = 0; c < 3; ++c)
    {
        for (int r = 0; r < 3; ++r)
        {
            largest = std::max(largest, std::abs(other.linear[c][r]));
            difference = std::max(difference, std::abs(linear[c][r] - other.linear[c][r]));
        }
    }
    return difference <= 1e-3f * largest;
}

BreakableComponent::Recipe BreakableComponent::currentRecipe() const
{
    Recipe recipe;
    recipe.pieceCount = std::clamp(fragmentCount, MIN_PIECES, MAX_PIECES);
    recipe.separateInside = insideMaterial != nullptr;
    const Entity* owner = getOwner();
    const auto* renderer = owner ? owner->getComponent<MeshRenderer>() : nullptr;
    if (renderer && renderer->getMesh())
    {
        recipe.meshContentId = renderer->getMesh()->getContentId();
    }
    if (owner)
    {
        const glm::mat4 world = owner->getWorldMatrix();
        recipe.linear = glm::transpose(glm::mat3_cast(worldRotationOf(world))) * glm::mat3(world);
    }
    return recipe;
}

bool BreakableComponent::updatePieces(JobSystem& jobs, bool mayUseGpu)
{
    if (m_fractured)
    {
        return false;
    }

    const Recipe wanted = currentRecipe();
    const bool upToDate = m_status != FractureStatus::NotPrepared && m_recipe.matches(wanted);
    if (upToDate && !m_cut)
    {
        return false;
    }
    if (!upToDate)
    {
        m_status = FractureStatus::NotPrepared;  // the old pieces no longer fit
    }
    // One cut at a time, even while a size is being dragged.
    if (!mayUseGpu || (m_cut && !m_cut->done.load(std::memory_order_acquire)))
    {
        return false;
    }
    if (upToDate)
    {
        finishCut();
    }
    else
    {
        startCut(jobs, wanted);
    }
    return true;
}

void BreakableComponent::startCut(JobSystem& jobs, const Recipe& recipe)
{
    m_recipe = recipe;
    m_cut.reset();
    m_pieces.clear();

    FractureSource source;
    source.linear = recipe.linear;
    source.pieceCount = recipe.pieceCount;
    source.separateInside = recipe.separateInside;
    const auto* renderer = getOwner() ? getOwner()->getComponent<MeshRenderer>() : nullptr;
    if (!renderer || !renderer->getMesh())
    {
        m_status = FractureStatus::NoMesh;
        return;
    }
    if (renderer->getMesh()->getIndexCount() / 3 > MAX_FRACTURE_TRIANGLES)
    {
        m_status = FractureStatus::TooManyTriangles;  // before reading it all back
        return;
    }
    renderer->getMesh()->readGeometry(source.vertices, source.indices);

    m_status = FractureStatus::Preparing;
    m_cut = std::make_shared<Cut>();
    jobs.submitBackground([cut = m_cut, work = std::move(source)]()
    {
        try
        {
            cut->result = cutIntoPieces(work);
        }
        catch (const std::exception& e)
        {
            Logger::error(std::string("Breakable: cutting the pieces failed: ") + e.what());
            cut->result.pieces.clear();
            cut->result.status = FractureStatus::TooThin;
        }
        cut->done.store(true, std::memory_order_release);
    });
}

void BreakableComponent::finishCut()
{
    const std::shared_ptr<Cut> cut = std::exchange(m_cut, nullptr);
    m_status = cut->result.status;
    m_pieces.reserve(cut->result.pieces.size());
    for (FracturePiece& piece : cut->result.pieces)
    {
        BreakablePiece ready;
        ready.outer = uploadMesh(piece.vertices, piece.indices);
        ready.inside = uploadMesh(piece.insideVertices, piece.insideIndices);
        ready.hull = std::move(piece.hull);
        ready.centroid = piece.centroid;
        ready.volume = piece.volume;
        m_pieces.push_back(std::move(ready));
    }
    if (const char* problem = statusProblem(m_status))
    {
        Logger::warning("Breakable '" + (getOwner() ? getOwner()->getName() : std::string("?"))
                        + "': " + problem);
    }
}

std::vector<BreakablePiece> BreakableComponent::shatter()
{
    m_fractured = true;
    return std::exchange(m_pieces, {});
}

const char* breakableProblem(const Entity& entity)
{
    const auto* breakable = entity.getComponent<BreakableComponent>();
    if (!breakable)
    {
        return "It has no Breakable component.";
    }
    if (breakable->isFractured())
    {
        return "Broken.";
    }
    if (!breakable->isEnabled())
    {
        return "Will not break: this component is switched off.";
    }
    if (const char* problem = statusProblem(breakable->getStatus()))
    {
        return problem;
    }
    const auto* body = entity.getComponent<RigidBody>();
    if (!body || !body->isEnabled())
    {
        return "Will not break: add a RigidBody, so that things can hit it.";
    }
    if (!body->hasBody())
    {
        return "Will not break: its Rigid Body could not be made. Check the body's shape and size.";
    }
    return nullptr;
}

} // namespace Vestige
