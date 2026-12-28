// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_panel.cpp
/// @brief SpritePanel implementation.
#include "editor/panels/sprite_panel.h"

#include "editor/dialog_layout.h"
#include "editor/command_history.h"
#include "editor/commands/add_component_command.h"
#include "editor/commands/component_property_command.h"
#include "editor/selection.h"
#include "renderer/sprite_atlas.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"

#include <imgui.h>

#include <memory>
#include <vector>

namespace Vestige
{

namespace
{

/// What the panel sets on a sprite.
struct SpriteImage
{
    std::shared_ptr<SpriteAtlas> atlas;
    std::string frameName;
};

/// Gives the entity's sprite another image, as one undo step.
void setSpriteImage(Scene& scene, const Entity& entity, const SpriteComponent& sprite,
                    const SpriteImage& image, const char* description, CommandHistory* history)
{
    const auto apply = [&scene, entityId = entity.getId()](const SpriteImage& shown)
    {
        Entity* owner = scene.findEntityById(entityId);
        if (auto* target = owner ? owner->getComponent<SpriteComponent>() : nullptr)
        {
            target->atlas = shown.atlas;
            target->frameName = shown.frameName;
        }
    };
    if (!history)
    {
        apply(image);
    }
    else if (image.atlas != sprite.atlas || image.frameName != sprite.frameName)
    {
        history->execute(std::make_unique<ComponentPropertyCommand<SpriteImage>>(
            SpriteImage{sprite.atlas, sprite.frameName}, image, description, apply));
    }
}

} // namespace

bool SpritePanel::loadAtlasFromPath(const std::string& jsonPath, ResourceManager* resources)
{
    auto atlas = resources ? resources->loadSpriteAtlas(jsonPath)
                           : SpriteAtlas::loadFromJson(jsonPath);
    if (!atlas)
    {
        m_lastLoadError = "Could not load " + jsonPath
                          + " (it must be an atlas file in the asset folders)";
        return false;
    }
    m_atlas = std::move(atlas);
    m_frameNames = m_atlas->frameNames();
    m_lastLoadedPath = jsonPath;
    m_lastLoadError.clear();
    if (resources && resources->isDefaultTexture(m_atlas->texture()))
    {
        m_lastLoadError = "Could not load its image: " + m_atlas->imageName();
    }
    return true;
}

void SpritePanel::draw(Scene* scene, Selection* selection, CommandHistory* history,
                       ResourceManager* resources)
{
    if (!m_visible)
    {
        return;
    }

    if (!beginPanel("Sprite Atlas", &m_visible))
    {
        ImGui::End();
        return;
    }

    // --- Load row ---
    static char pathBuf[512] = {0};
    ImGui::InputText("JSON path", pathBuf, sizeof(pathBuf));
    ImGui::SameLine();
    if (ImGui::Button("Load"))
    {
        loadAtlasFromPath(pathBuf, resources);
    }

    if (!m_lastLoadError.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.3f, 1.0f), "%s",
                           m_lastLoadError.c_str());
    }

    if (!m_atlas)
    {
        ImGui::TextDisabled("No atlas loaded. TexturePacker JSON-Array "
                            "or JSON-Hash both work.");
        ImGui::End();
        return;
    }

    // --- Loaded atlas info ---
    ImGui::Separator();
    ImGui::Text("Image: %s", m_atlas->imageName().c_str());
    ImGui::Text("Size:  %d × %d",
                static_cast<int>(m_atlas->atlasSize().x),
                static_cast<int>(m_atlas->atlasSize().y));
    ImGui::Text("Frames: %zu", m_atlas->frameCount());

    if (ImGui::CollapsingHeader("Frames", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (ImGui::BeginChild("##framelist", ImVec2(0, scaledPx(200.0f)), true))
        {
            // Names cached at load; only the visible rows are submitted.
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(m_frameNames.size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                {
                    const std::string& name = m_frameNames[static_cast<std::size_t>(i)];
                    if (ImGui::Selectable(name.c_str()))
                    {
                        m_selectedFrame = name;
                    }
                }
            }
        }
        ImGui::EndChild();
    }

    // --- Assign to selected entity ---
    ImGui::Separator();
    Entity* selectedEntity = nullptr;
    if (selection && scene)
    {
        selectedEntity = selection->getPrimaryEntity(*scene);
    }
    if (!selectedEntity)
    {
        ImGui::TextDisabled("Select an entity to assign the atlas to.");
    }
    else
    {
        ImGui::Text("Selected: %s", selectedEntity->getName().c_str());
        auto* sprite = selectedEntity->getComponent<SpriteComponent>();
        if (!sprite)
        {
            if (ImGui::Button("Add SpriteComponent"))
            {
                sprite = selectedEntity->addComponent<SpriteComponent>();
                if (history)
                {
                    history->execute(std::make_unique<AddComponentCommand>(
                        *scene, *selectedEntity,
                        std::vector<uint32_t>{ComponentTypeId::get<SpriteComponent>()},
                        "SpriteComponent"));
                }
            }
        }
        if (sprite)
        {
            if (ImGui::Button("Assign atlas to selected"))
            {
                SpriteImage image{m_atlas, sprite->frameName};
                if (image.frameName.empty() && !m_frameNames.empty())
                {
                    image.frameName = m_frameNames.front();
                }
                setSpriteImage(*scene, *selectedEntity, *sprite, image, "Assign sprite atlas",
                               history);
            }
            if (!m_selectedFrame.empty() && sprite->atlas == m_atlas)
            {
                ImGui::SameLine();
                if (ImGui::Button("Use selected frame"))
                {
                    setSpriteImage(*scene, *selectedEntity, *sprite, {m_atlas, m_selectedFrame},
                                   "Change sprite frame", history);
                }
            }
        }
    }

    ImGui::End();
}

} // namespace Vestige
