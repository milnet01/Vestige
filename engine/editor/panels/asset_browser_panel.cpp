// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file asset_browser_panel.cpp
/// @brief Asset browser panel implementation.
#include "editor/panels/asset_browser_panel.h"
#include "editor/dialog_layout.h"
#include "resource/resource_manager.h"
#include "core/logger.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <vector>

namespace Vestige
{

namespace
{

/// One directory entry, read without throwing.
struct ListedEntry
{
    std::filesystem::path path;
    bool isDirectory = false;
    bool isRegularFile = false;
    std::filesystem::file_time_type writeTime{};
};

/// Lists @p dir without throwing: a folder deleted or made unreadable while
/// the browser shows it must not throw out of draw(). A folder that cannot be
/// read lists as empty, or as far as it was read.
std::vector<ListedEntry> listDirectory(const std::string& dir)
{
    namespace fs = std::filesystem;
    std::vector<ListedEntry> listed;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    {
        ListedEntry entry;
        entry.path = it->path();
        std::error_code statEc;
        entry.isDirectory = it->is_directory(statEc);
        entry.isRegularFile = !entry.isDirectory && it->is_regular_file(statEc);
        if (entry.isRegularFile)
        {
            entry.writeTime = it->last_write_time(statEc);
        }
        listed.push_back(std::move(entry));
    }
    return listed;
}

} // namespace

// ---------------------------------------------------------------------------
// Initialization
// ---------------------------------------------------------------------------

void AssetBrowserPanel::initialize(const std::string& assetsPath,
                                   ResourceManager& resources)
{
    m_rootPath = assetsPath;
    m_currentPath = assetsPath;
    m_resources = &resources;
    m_initialized = true;

    scanDirectory(m_currentPath);
    Logger::info("AssetBrowserPanel initialized: " + assetsPath);
}

// ---------------------------------------------------------------------------
// Asset type classification
// ---------------------------------------------------------------------------

AssetType AssetBrowserPanel::classifyExtension(const std::string& ext)
{
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
        ext == ".bmp" || ext == ".tga" || ext == ".hdr" || ext == ".exr")
    {
        return AssetType::TEXTURE;
    }
    if (ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".fbx")
    {
        return AssetType::MESH;
    }
    if (ext == ".json")
    {
        return AssetType::PREFAB;
    }
    if (ext == ".vert" || ext == ".frag" || ext == ".glsl" ||
        ext == ".comp" || ext == ".geom")
    {
        return AssetType::SHADER;
    }
    return AssetType::UNKNOWN;
}

// ---------------------------------------------------------------------------
// Directory scanning
// ---------------------------------------------------------------------------

void AssetBrowserPanel::scanDirectory(const std::string& path)
{
    m_entries.clear();
    m_subfolderCache.clear();  // a folder made or removed here shows at once
    // Clear the thumbnail queue for the new directory
    while (!m_thumbnailQueue.empty())
    {
        m_thumbnailQueue.pop();
    }

    for (const auto& entry : listDirectory(path))
    {
        AssetEntry ae;
        ae.fullPath = entry.path.string();
        ae.name = entry.path.filename().string();

        // Skip hidden files
        if (!ae.name.empty() && ae.name[0] == '.')
        {
            continue;
        }

        if (entry.isDirectory)
        {
            ae.isDirectory = true;
            ae.type = AssetType::DIRECTORY;
        }
        else if (entry.isRegularFile)
        {
            ae.extension = entry.path.extension().string();
            // Lowercase the extension for comparison
            std::transform(ae.extension.begin(), ae.extension.end(),
                           ae.extension.begin(),
                           [](unsigned char c) { return std::tolower(c); });
            ae.type = classifyExtension(ae.extension);

            // Check thumbnail cache
            auto it = m_thumbnailCache.find(ae.fullPath);
            if (it != m_thumbnailCache.end())
            {
                ae.thumbnail = it->second;
                ae.thumbnailLoaded = true;
            }
        }

        m_entries.push_back(std::move(ae));
    }

    // Sort: directories first, then alphabetically
    std::sort(m_entries.begin(), m_entries.end(),
        [](const AssetEntry& a, const AssetEntry& b)
        {
            if (a.isDirectory != b.isDirectory)
            {
                return a.isDirectory;
            }
            return a.name < b.name;
        });

    // Hold only this folder's thumbnails: the held textures stay out of the
    // texture cache's eviction, and other folders' would only pile up.
    std::unordered_map<std::string, std::shared_ptr<Texture>> kept;
    for (const auto& entry : m_entries)
    {
        if (entry.thumbnail)
        {
            kept.emplace(entry.fullPath, entry.thumbnail);
        }
    }
    m_thumbnailCache = std::move(kept);
    m_filterDirty = true;

    // Queue texture thumbnails for loading
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        if (m_entries[i].type == AssetType::TEXTURE && !m_entries[i].thumbnailLoaded)
        {
            m_thumbnailQueue.push(i);
        }
    }
}

// ---------------------------------------------------------------------------
// Thumbnail loading (one per frame)
// ---------------------------------------------------------------------------

void AssetBrowserPanel::processOneThumbnail()
{
    if (m_thumbnailQueue.empty() || !m_resources)
    {
        return;
    }

    size_t idx = m_thumbnailQueue.front();
    m_thumbnailQueue.pop();

    if (idx >= m_entries.size())
    {
        return;
    }

    auto& entry = m_entries[idx];
    if (entry.thumbnailLoaded || entry.type != AssetType::TEXTURE)
    {
        return;
    }

    // Load texture via ResourceManager (cached, so no duplicate loading)
    bool isLinear = false; // Display as sRGB for browser thumbnails
    auto tex = m_resources->loadTexture(entry.fullPath, isLinear);
    if (tex && tex->isLoaded())
    {
        // Keep the shared_ptr, not the GL name: the texture cache evicts
        // entries nobody else holds, and eviction deletes the GL texture.
        entry.thumbnail = tex;
        entry.thumbnailLoaded = true;
        m_thumbnailCache[entry.fullPath] = std::move(tex);
    }
}

// ---------------------------------------------------------------------------
// File change polling
// ---------------------------------------------------------------------------

void AssetBrowserPanel::pollFileChanges()
{
    auto now = std::chrono::steady_clock::now();
    if (now - m_lastPoll < m_pollInterval)
    {
        return;
    }
    m_lastPoll = now;
    m_subfolderCache.clear();  // the tree re-reads its folders at this pace

    namespace fs = std::filesystem;

    std::error_code ec;
    if (!fs::exists(m_currentPath, ec))
    {
        return;
    }

    bool needsRescan = false;

    // Build current snapshot
    std::unordered_map<std::string, fs::file_time_type> current;
    for (const auto& entry : listDirectory(m_currentPath))
    {
        if (entry.isRegularFile || entry.isDirectory)
        {
            current[entry.path.string()] = entry.writeTime;
        }
    }

    // Check for changes. A file rewritten in place is reloaded into the
    // shared texture cache, so its thumbnail and every material using it
    // show the new image; its old thumbnail id is forgotten.
    if (current.size() != m_fileTimestamps.size())
    {
        needsRescan = true;
    }
    for (const auto& [path, time] : current)
    {
        auto it = m_fileTimestamps.find(path);
        if (it == m_fileTimestamps.end())
        {
            needsRescan = true;
        }
        else if (it->second != time)
        {
            needsRescan = true;
            m_thumbnailCache.erase(path);
            if (m_resources)
            {
                m_resources->reloadTexture(path);
            }
        }
    }

    m_fileTimestamps = std::move(current);

    if (needsRescan)
    {
        scanDirectory(m_currentPath);
    }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void AssetBrowserPanel::draw()
{
    if (!m_initialized)
    {
        ImGui::Text("Asset browser not initialized.");
        return;
    }

    // Process one thumbnail per frame
    processOneThumbnail();

    // Poll for file changes
    pollFileChanges();

    drawSearchBar();
    drawBreadcrumbs();

    ImGui::Separator();

    // Two-column layout: folder tree on left, grid on right
    // Enlarged, the tree leaves most of a narrow panel to the files.
    const float treeWidth = std::min(scaledPx(150.0f),
                                     std::max(150.0f, ImGui::GetContentRegionAvail().x * 0.35f));

    ImGui::BeginChild("##FolderTree", ImVec2(treeWidth, 0), true);
    drawFolderTree(m_rootPath, "assets");
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##AssetGrid", ImVec2(0, 0), true);
    drawGrid();
    ImGui::EndChild();
}

void AssetBrowserPanel::drawSearchBar()
{
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - scaledPx(100.0f));
    if (ImGui::InputTextWithHint("##Search", "Search assets...",
                                  m_searchBuffer, sizeof(m_searchBuffer)))
    {
        // Search filter is applied in drawGrid
    }
    ImGui::SameLine();

    // Thumbnail size slider
    ImGui::SetNextItemWidth(scaledPx(80.0f));
    ImGui::SliderFloat("##Size", &m_thumbnailSize, 32.0f, 128.0f, "%.0f",
                       ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Thumbnail size");
    }
}

void AssetBrowserPanel::drawBreadcrumbs()
{
    namespace fs = std::filesystem;

    // Build breadcrumb segments from root to current
    fs::path rootP(m_rootPath);
    fs::path currentP(m_currentPath);

    // Calculate relative path from root
    std::string relative;
    if (currentP.string().find(rootP.string()) == 0)
    {
        relative = currentP.string().substr(rootP.string().size());
    }

    // Root button
    if (ImGui::SmallButton("assets"))
    {
        m_currentPath = m_rootPath;
        scanDirectory(m_currentPath);
    }

    // Path segments
    if (!relative.empty())
    {
        fs::path relP(relative);
        std::string accumulated = m_rootPath;
        for (const auto& segment : relP)
        {
            std::string seg = segment.string();
            if (seg.empty() || seg == "/")
            {
                continue;
            }
            accumulated += "/" + seg;
            ImGui::SameLine();
            ImGui::TextDisabled(">");
            ImGui::SameLine();
            if (ImGui::SmallButton(seg.c_str()))
            {
                m_currentPath = accumulated;
                scanDirectory(m_currentPath);
            }
        }
    }
}

const std::vector<std::string>& AssetBrowserPanel::subfolders(const std::string& path)
{
    auto it = m_subfolderCache.find(path);
    if (it != m_subfolderCache.end())
    {
        return it->second;
    }
    std::vector<std::string> names;
    for (const auto& entry : listDirectory(path))
    {
        if (entry.isDirectory)
        {
            std::string name = entry.path.filename().string();
            if (!name.empty() && name[0] != '.')
            {
                names.push_back(std::move(name));
            }
        }
    }
    std::sort(names.begin(), names.end());
    return m_subfolderCache.emplace(path, std::move(names)).first->second;
}

void AssetBrowserPanel::drawFolderTree(const std::string& path,
                                       const std::string& displayName)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow
                             | ImGuiTreeNodeFlags_SpanAvailWidth;

    if (path == m_currentPath)
    {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    // Check if directory has subdirectories
    const std::vector<std::string>& subdirs = subfolders(path);
    if (subdirs.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }

    bool open = ImGui::TreeNodeEx(displayName.c_str(), flags);

    // Click to navigate
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
    {
        m_currentPath = path;
        scanDirectory(m_currentPath);
    }

    if (open)
    {
        // A copy: a click on a child navigates, which clears the cache.
        const std::vector<std::string> children = subdirs;
        for (const auto& subdir : children)
        {
            drawFolderTree(path + "/" + subdir, subdir);
        }

        ImGui::TreePop();
    }
}

void AssetBrowserPanel::rebuildFilter()
{
    const auto lower = [](std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    m_filteredFor = m_searchBuffer;
    const std::string searchStr = lower(m_filteredFor);
    m_filtered.clear();
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        if (searchStr.empty()
            || lower(m_entries[i].name).find(searchStr) != std::string::npos)
        {
            m_filtered.push_back(i);
        }
    }
    m_filterDirty = false;
}

void AssetBrowserPanel::drawGrid()
{
    float panelWidth = ImGui::GetContentRegionAvail().x;
    const float thumbnailSize = scaledPx(m_thumbnailSize);
    float cellSize = thumbnailSize + scaledPx(16.0f);
    int columns = std::max(1, static_cast<int>(panelWidth / cellSize));

    // Back button if not at root
    if (m_currentPath != m_rootPath)
    {
        if (ImGui::Button("<- Back", ImVec2(fittedButtonWidth("<- Back", cellSize), scaledPx(24.0f))))
        {
            namespace fs = std::filesystem;
            m_currentPath = fs::path(m_currentPath).parent_path().string();
            scanDirectory(m_currentPath);
            return;
        }
    }

    // The filtered list is rebuilt only when the search text or the
    // folder's entries change, not every frame.
    if (m_filterDirty || m_filteredFor != m_searchBuffer)
    {
        rebuildFilter();
    }

    int col = 0;
    for (const size_t i : m_filtered)
    {
        const auto& entry = m_entries[i];

        ImGui::PushID(static_cast<int>(i));

        ImGui::BeginGroup();

        // Draw thumbnail or type label
        ImVec2 thumbSize(thumbnailSize, thumbnailSize);

        if (entry.isDirectory)
        {
            // Folder "icon" (colored button)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.3f, 0.25f, 0.15f, 1.0f));
            if (ImGui::Button("[DIR]", thumbSize))
            {
                m_currentPath = entry.fullPath;
                scanDirectory(m_currentPath);
                ImGui::PopStyleColor();
                ImGui::EndGroup();
                ImGui::PopID();
                return;
            }
            ImGui::PopStyleColor();
        }
        else if (entry.thumbnailLoaded && entry.thumbnail)
        {
            // Texture thumbnail
            ImTextureID texId = static_cast<ImTextureID>(
                static_cast<uintptr_t>(entry.thumbnail->getId()));
            ImGui::Image(texId, thumbSize, ImVec2(0, 1), ImVec2(1, 0));

            // Double-click handling could go here in the future
        }
        else
        {
            // Type-based label button
            const char* typeLabel = "FILE";
            ImVec4 btnColor(0.2f, 0.2f, 0.2f, 1.0f);
            switch (entry.type)
            {
                case AssetType::TEXTURE: typeLabel = "TEX";  btnColor = ImVec4(0.2f, 0.35f, 0.2f, 1.0f); break;
                case AssetType::MESH:    typeLabel = "MESH"; btnColor = ImVec4(0.2f, 0.2f, 0.35f, 1.0f); break;
                case AssetType::PREFAB:  typeLabel = "PRE";  btnColor = ImVec4(0.35f, 0.2f, 0.35f, 1.0f); break;
                case AssetType::SHADER:  typeLabel = "GLSL"; btnColor = ImVec4(0.35f, 0.35f, 0.2f, 1.0f); break;
                default: break;
            }
            ImGui::PushStyleColor(ImGuiCol_Button, btnColor);
            ImGui::Button(typeLabel, thumbSize);
            ImGui::PopStyleColor();
        }

        // Drag-drop source for non-directory assets
        if (!entry.isDirectory && ImGui::BeginDragDropSource(
                ImGuiDragDropFlags_SourceAllowNullID))
        {
            const char* path = entry.fullPath.c_str();
            ImGui::SetDragDropPayload("ASSET_PATH", path,
                                      entry.fullPath.size() + 1);
            ImGui::Text("%s", entry.name.c_str());
            ImGui::EndDragDropSource();
        }

        // Double-click opens in appropriate viewer
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)
            && !entry.isDirectory)
        {
            m_pendingOpenPath = entry.fullPath;
            m_pendingOpenType = entry.type;
        }

        // Tooltip with full filename
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", entry.name.c_str());
        }

        // Filename label (truncated to thumbnail width)
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + thumbnailSize);
        ImGui::TextWrapped("%s", entry.name.c_str());
        ImGui::PopTextWrapPos();

        ImGui::EndGroup();

        ImGui::PopID();

        // Grid wrapping
        col++;
        if (col < columns)
        {
            ImGui::SameLine();
        }
        else
        {
            col = 0;
        }
    }
}

} // namespace Vestige
