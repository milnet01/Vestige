// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file path_tool.cpp
/// @brief PathTool implementation -- interactive spline-based path/road creation.
#include "editor/tools/path_tool.h"
#include "editor/commands/composite_command.h"
#include "editor/commands/create_entity_command.h"
#include "editor/commands/density_paint_command.h"
#include "editor/commands/paint_foliage_command.h"
#include "editor/commands/paint_scatter_command.h"
#include "editor/dialog_layout.h"
#include "editor/commands/place_tree_command.h"
#include "editor/command_history.h"
#include "environment/foliage_manager.h"
#include "environment/spline_path.h"
#include "scene/scene.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "resource/resource_manager.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/debug_draw.h"
#include "utils/procedural_mesh.h"
#include "core/logger.h"

#include <algorithm>
#include <imgui.h>

#include <memory>
#include <string>

namespace Vestige
{

namespace
{
// One range per field, shared by the widgets and clampParameters(). A typed
// 0 samples divided by zero; 65 or more built a path the loader refuses; a
// huge count reserved billions of points (3D_E-1114).
constexpr float kMinPathWidth = 0.2f;
constexpr float kMaxPathWidth = 20.0f;
constexpr int   kMinSamples   = 2;
constexpr int   kMaxSamples   = 50;
}  // namespace

void PathTool::clampParameters()
{
    pathWidth = std::clamp(pathWidth, kMinPathWidth, kMaxPathWidth);
    samplesPerSegment = std::clamp(samplesPerSegment, kMinSamples, kMaxSamples);
}

void PathTool::activate()
{
    m_spline.clear();
    m_state = State::PLACING_POINTS;
    Logger::info("PathTool: activated, click to place waypoints");
}

void PathTool::cancel()
{
    m_spline.clear();
    m_state = State::INACTIVE;
    Logger::info("PathTool: cancelled");
}

bool PathTool::processClick(const glm::vec3& hitPoint)
{
    if (m_state != State::PLACING_POINTS)
    {
        return false;
    }

    m_spline.addPoint(hitPoint);
    Logger::info("PathTool: added waypoint #" + std::to_string(m_spline.getPointCount())
                 + " at (" + std::to_string(hitPoint.x) + ", "
                 + std::to_string(hitPoint.y) + ", "
                 + std::to_string(hitPoint.z) + ")");
    return true;
}

bool PathTool::finishPath(Scene& scene, ResourceManager& resources,
                          CommandHistory& history, FoliageManager* foliage)
{
    if (m_spline.getPointCount() < 2)
    {
        Logger::warning("PathTool: need at least 2 waypoints to create a path");
        return false;
    }

    generatePathMesh(scene, resources, history, foliage);
    m_spline.clear();
    m_state = State::INACTIVE;
    return true;
}

void PathTool::queueDebugDraw(const glm::vec3& currentHit) const
{
    if (m_state != State::PLACING_POINTS)
    {
        return;
    }

    glm::vec3 yellow(1.0f, 1.0f, 0.0f);
    glm::vec3 green(0.0f, 1.0f, 0.0f);
    glm::vec3 cyan(0.0f, 1.0f, 1.0f);
    float markerSize = 0.15f;

    // Draw straight lines between control points (yellow)
    for (size_t i = 0; i < m_spline.getPointCount(); ++i)
    {
        const glm::vec3& pt = m_spline.getPoint(i);

        // Draw cross marker at each control point
        DebugDraw::line(pt - glm::vec3(markerSize, 0.0f, 0.0f),
                        pt + glm::vec3(markerSize, 0.0f, 0.0f), yellow);
        DebugDraw::line(pt - glm::vec3(0.0f, markerSize, 0.0f),
                        pt + glm::vec3(0.0f, markerSize, 0.0f), yellow);
        DebugDraw::line(pt - glm::vec3(0.0f, 0.0f, markerSize),
                        pt + glm::vec3(0.0f, 0.0f, markerSize), yellow);

        // Draw yellow line to next control point
        if (i + 1 < m_spline.getPointCount())
        {
            DebugDraw::line(pt, m_spline.getPoint(i + 1), yellow);
        }
    }

    // Draw line from last control point to current cursor position
    if (m_spline.getPointCount() > 0)
    {
        DebugDraw::line(m_spline.getPoint(m_spline.getPointCount() - 1),
                        currentHit, yellow);
    }

    // Draw the smooth spline curve (green) if we have enough points
    if (m_spline.getPointCount() >= 2)
    {
        std::vector<glm::vec3> samples = m_spline.sample(samplesPerSegment);

        for (size_t i = 1; i < samples.size(); ++i)
        {
            DebugDraw::line(samples[i - 1], samples[i], green);
        }

        // Draw width indicators at each sample point (cyan)
        glm::vec3 up(0.0f, 1.0f, 0.0f);
        float maxT = static_cast<float>(m_spline.getPointCount() - 1);
        int totalSamples = static_cast<int>((m_spline.getPointCount() - 1))
                           * samplesPerSegment + 1;

        for (int i = 0; i < totalSamples; ++i)
        {
            float t = static_cast<float>(i) / static_cast<float>(samplesPerSegment);
            t = glm::clamp(t, 0.0f, maxT);

            // sample() evaluates the same t values, so reuse its positions.
            glm::vec3 pos = samples[static_cast<size_t>(i)];
            glm::vec3 tangent = m_spline.evaluateTangent(t);
            float tangentLen = glm::length(tangent);

            if (tangentLen < 0.0001f)
            {
                continue;
            }

            // A vertical tangent has no sideways direction to draw.
            const glm::vec3 side = glm::cross(glm::normalize(tangent), up);
            if (glm::length(side) < 1e-4f)
            {
                continue;
            }
            glm::vec3 right = glm::normalize(side);

            glm::vec3 left = pos - right * (pathWidth * 0.5f);
            glm::vec3 rightEdge = pos + right * (pathWidth * 0.5f);
            DebugDraw::line(left, rightEdge, cyan);
        }
    }
}

void PathTool::drawConfigPanel()
{
    if (m_state == State::INACTIVE)
    {
        return;
    }

    ImGui::SetNextWindowSize(dialogSize(300.0f, 260.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Path Tool", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text("Path Configuration");
        ImGui::Separator();

        // Preset combo
        const char* presetNames[] = {"Narrow Footpath", "Wide Road", "Stone Walkway"};
        int currentPreset = static_cast<int>(preset);
        if (ImGui::Combo("Preset", &currentPreset, presetNames, 3))
        {
            preset = static_cast<PathPreset>(currentPreset);
            applyPreset(preset);
        }

        ImGui::DragFloat("Width (m)", &pathWidth, 0.1f, kMinPathWidth, kMaxPathWidth, "%.1f",
                         ImGuiSliderFlags_AlwaysClamp);
        ImGui::DragInt("Samples/Segment", &samplesPerSegment, 1, kMinSamples, kMaxSamples, "%d",
                       ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("Clear plants under path", &clearPlants);
        clampParameters();

        ImGui::Separator();
        ImGui::Text("Waypoints placed: %zu", m_spline.getPointCount());

        if (m_spline.getPointCount() >= 2)
        {
            float approxLength = m_spline.getApproxLength(samplesPerSegment);
            ImGui::Text("Approx. length: %.1f m", static_cast<double>(approxLength));
        }

        ImGui::Separator();

        // Finish Path button (enabled when >= 2 points)
        if (m_spline.getPointCount() >= 2)
        {
            if (fittedButton("Finish Path", 120.0f))
            {
                m_state = State::FINISHED;
            }
            sameLineInBox(fittedButtonWidth("Undo Last Point", 140.0f));
        }

        // Undo last point button
        if (m_spline.getPointCount() > 0)
        {
            if (fittedButton("Undo Last Point", 140.0f))
            {
                // Rebuild spline without the last point
                std::vector<glm::vec3> points;
                for (size_t i = 0; i < m_spline.getPointCount() - 1; ++i)
                {
                    points.push_back(m_spline.getPoint(i));
                }
                m_spline.clear();
                for (const auto& p : points)
                {
                    m_spline.addPoint(p);
                }
                Logger::info("PathTool: removed last waypoint");
            }
            sameLineInBox(fittedButtonWidth("Cancel", 80.0f));
        }

        if (fittedButton("Cancel", 80.0f))
        {
            cancel();
        }
    }
    ImGui::End();
}

void PathTool::applyPreset(PathPreset p)
{
    switch (p)
    {
        case PathPreset::NARROW_FOOTPATH:
            pathWidth = 1.0f;
            break;
        case PathPreset::WIDE_ROAD:
            pathWidth = 4.0f;
            break;
        case PathPreset::STONE_WALKWAY:
            pathWidth = 2.0f;
            break;
    }
}

void PathTool::generatePathMesh(Scene& scene, ResourceManager& resources,
                                CommandHistory& history, FoliageManager* foliage)
{
    clampParameters();
    std::vector<glm::vec3> points;
    points.reserve(m_spline.getPointCount());
    for (size_t i = 0; i < m_spline.getPointCount(); ++i)
    {
        points.push_back(m_spline.getPoint(i));
    }

    auto mesh = std::make_shared<Mesh>(
        ProceduralMeshBuilder::createPath(points, pathWidth, samplesPerSegment));
    if (mesh->getIndexCount() == 0)
    {
        Logger::warning("PathTool: not enough sample points to generate mesh");
        return;
    }

    // Create the path entity
    Entity* entity = scene.createEntity("Path");

    auto material = resources.createMaterial(
        "__editor_mat_" + std::to_string(entity->getId()));
    material->setType(MaterialType::PBR);
    material->setAlbedo(glm::vec3(0.6f, 0.55f, 0.45f)); // Earthy path color
    material->setMetallic(0.0f);
    material->setRoughness(0.8f);
    entity->addComponent<MeshRenderer>(mesh, material);

    // Register with undo system
    std::vector<std::unique_ptr<EditorCommand>> commands;
    commands.push_back(std::make_unique<CreateEntityCommand>(scene, entity->getId()));
    if (foliage && clearPlants)
    {
        clearPlantsUnderPath(*foliage, commands);
    }
    if (commands.size() == 1)
    {
        history.execute(std::move(commands.front()));
    }
    else
    {
        history.execute(std::make_unique<CompositeCommand>("Create path", std::move(commands)));
    }

    float pathLength = m_spline.getApproxLength(samplesPerSegment);
    Logger::info("PathTool: created path (" + std::to_string(pathLength)
                 + "m long, " + std::to_string(pathWidth)
                 + "m wide, " + std::to_string(m_spline.getPointCount())
                 + " waypoints)");
}

void PathTool::clearPlantsUnderPath(FoliageManager& foliage,
                                    std::vector<std::unique_ptr<EditorCommand>>& commands) const
{
    // Follow the points the mesh is built from: SplinePath curves differently
    // between waypoints, so the placed waypoints alone would clear a strip
    // beside the path on a bend.
    SplinePath strip;
    strip.width = pathWidth * 0.5f;  // clearing reaches this far to each side
    for (const glm::vec3& point : m_spline.sample(samplesPerSegment))
    {
        strip.addWaypoint(point);
    }

    ClearedInstances cleared;
    foliage.clearAlongPath(strip, clearMargin, &cleared);
    if (!cleared.foliage.empty())
    {
        commands.push_back(std::make_unique<PaintFoliageCommand>(
            foliage, std::vector<FoliageInstanceRef>{}, std::move(cleared.foliage)));
    }
    if (!cleared.scatter.empty())
    {
        std::vector<ScatterInstanceRef> removed;
        for (const auto& [chunkKey, instance] : cleared.scatter)
        {
            removed.push_back({chunkKey, instance});
        }
        commands.push_back(std::make_unique<PaintScatterCommand>(
            foliage, std::vector<ScatterInstanceRef>{}, std::move(removed)));
    }
    if (!cleared.trees.empty())
    {
        std::vector<TreeInstanceRef> removed;
        for (const auto& [chunkKey, instance] : cleared.trees)
        {
            removed.push_back({chunkKey, instance});
        }
        commands.push_back(std::make_unique<PlaceTreeCommand>(
            foliage, std::vector<TreeInstanceRef>{}, std::move(removed)));
    }

    DensityMap& density = foliage.getDensityMap();
    if (density.isInitialized())
    {
        const std::vector<float> before = density.snapshot();
        density.clearAlongPath(strip, clearMargin);
        const std::vector<float> after = density.snapshot();
        if (after != before)
        {
            commands.push_back(std::make_unique<DensityPaintCommand>(density, before, after));
        }
    }
}

} // namespace Vestige
