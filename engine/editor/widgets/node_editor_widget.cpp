// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file node_editor_widget.cpp
/// @brief NodeEditorWidget implementation. Bridges to imgui-node-editor.
#include "editor/widgets/node_editor_widget.h"
#include "core/logger.h"
#include "utils/atomic_write.h"

#include <imgui_node_editor.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>

namespace Vestige
{

namespace ed = ax::NodeEditor;

namespace
{

/// @brief Parse NodeEditor.json and collect every node id that has a saved
/// location. Keys of the top-level "nodes" object are stringified node ids
/// prefixed with the object-type tag the library emits — e.g. "node:1".
/// Strip the prefix before converting. Malformed or missing files are
/// treated as "no persisted nodes" rather than an error — the caller falls
/// back to seeding from template defaults.
std::unordered_set<uintptr_t> parsePersistedNodeIds(const std::string& data)
{
    std::unordered_set<uintptr_t> ids;
    if (data.empty())
    {
        return ids;
    }
    try
    {
        const auto j = nlohmann::json::parse(data);
        const auto nodesIt = j.find("nodes");
        if (nodesIt == j.end() || !nodesIt->is_object())
        {
            return ids;
        }
        for (const auto& entry : nodesIt->items())
        {
            const std::string& key = entry.key();
            // The library tags ids as "node:<int>" (see
            // Serialization::GenerateObjectName in imgui_node_editor.cpp);
            // older files may use the bare integer form.
            constexpr const char* kPrefix = "node:";
            constexpr size_t kPrefixLen = 5;
            std::string numStr = key;
            if (numStr.rfind(kPrefix, 0) == 0)
            {
                numStr = numStr.substr(kPrefixLen);
            }
            try
            {
                ids.insert(std::stoull(numStr));
            }
            catch (...)
            {
                // Unexpected key format — skip it.
            }
        }
    }
    catch (const std::exception& e)
    {
        Logger::warning(std::string("[NodeEditor] Failed to parse settings "
                                    "JSON (persisted ids set will be "
                                    "empty): ") + e.what());
    }
    return ids;
}

/// @brief The canvas is drawn in screen pixels, so it grows with the text.
///        FontScaleMain, not the font size: the Formula Workbench has other text.
float canvasScale()
{
    return ImGui::GetStyle().FontScaleMain;
}

/// @brief The library's own look, grown by @a scale.
ed::Style scaledCanvasStyle(float scale)
{
    ed::Style style;
    ImVec4& padding = style.NodePadding;
    padding = ImVec4(padding.x * scale, padding.y * scale, padding.z * scale, padding.w * scale);
    for (float* size : {&style.NodeRounding, &style.NodeBorderWidth, &style.HoveredNodeBorderWidth,
                        &style.SelectedNodeBorderWidth, &style.PinRounding, &style.LinkStrength,
                        &style.FlowMarkerDistance, &style.FlowSpeed, &style.GroupRounding,
                        &style.GroupBorderWidth})
    {
        *size *= scale;
    }
    return style;
}

/// @brief Where the canvas draws a stored length: a whole pixel, as the library
///        keeps only those.
double canvasPx(double stored, float scale)
{
    return std::round(stored * static_cast<double>(scale));
}

nlohmann::json parseLayout(const std::string& layoutJson)
{
    return nlohmann::json::parse(layoutJson, nullptr, /*allow_exceptions=*/false);
}

/// @brief The number at @a path in @a root, if there is one.
std::optional<double> numberAt(const nlohmann::json& root, const char* path)
{
    const nlohmann::json::json_pointer pointer(path);
    if (!root.contains(pointer) || !root[pointer].is_number())
    {
        return std::nullopt;
    }
    return root[pointer].get<double>();
}

/// The parts of a saved node that are lengths on the canvas.
constexpr std::array<const char*, 4> NODE_LENGTHS = {
    "/location/x", "/location/y", "/group_size/x", "/group_size/y"};

/// @brief Turns the view saved at another text scale into one for @a scale: the
///        same middle at the same zoom. The library would fit the area that was
///        seen into the canvas, and so shrink the enlarged text again.
void moveViewToScale(nlohmann::json& view, float scale, ImVec2 canvasSize)
{
    const double factor =
        static_cast<double>(scale) / numberAt(view, "/text_scale").value_or(1.0);
    const auto left = numberAt(view, "/visible_rect/min/x");
    const auto top = numberAt(view, "/visible_rect/min/y");
    const auto right = numberAt(view, "/visible_rect/max/x");
    const auto bottom = numberAt(view, "/visible_rect/max/y");
    const double zoom = numberAt(view, "/zoom").value_or(0.0);
    if (factor == 1.0 || !left || !top || !right || !bottom || *left >= *right
        || *top >= *bottom || zoom <= 0.0)
    {
        return;
    }
    view["scroll"]["x"] = (*left + *right) * 0.5 * factor * zoom - static_cast<double>(canvasSize.x) * 0.5;
    view["scroll"]["y"] = (*top + *bottom) * 0.5 * factor * zoom - static_cast<double>(canvasSize.y) * 0.5;
    // Empty, so that the library takes the scroll and the zoom.
    view["visible_rect"]["max"] = view["visible_rect"]["min"];
}

/// @brief The stored layout as the library reads it on a canvas of @a scale.
std::string layoutForCanvas(const std::string& stored, float scale, ImVec2 canvasSize)
{
    nlohmann::json layout = parseLayout(stored);
    if (!layout.is_object())
    {
        return stored;  // the library reports it
    }
    if (layout.contains("nodes") && layout["nodes"].is_object())
    {
        for (auto& node : layout["nodes"])
        {
            for (const char* length : NODE_LENGTHS)
            {
                if (const auto value = numberAt(node, length))
                {
                    node[nlohmann::json::json_pointer(length)] = canvasPx(*value, scale);
                }
            }
        }
    }
    if (layout.contains("view") && layout["view"].is_object())
    {
        moveViewToScale(layout["view"], scale, canvasSize);
    }
    return layout.dump();
}

/// @brief What the library saves from a canvas of @a scale, brought into the
///        stored layout.
///
/// The library saves only the nodes drawn since the canvas was made, so those
/// of other graphs are kept from @a stored. A node that is still where
/// @a stored puts it keeps its stored numbers, so that rounding to whole pixels
/// does not move it a little with every change of scale.
/// @param placed Nodes the caller has put somewhere since the last save.
std::string layoutWithSaved(const std::string& stored, const std::string& saved, float scale,
                            const std::unordered_map<uintptr_t, std::pair<float, float>>& placed)
{
    nlohmann::json layout = parseLayout(saved);
    if (!layout.is_object())
    {
        return saved;
    }
    const nlohmann::json before = parseLayout(stored);
    nlohmann::json nodes = nlohmann::json::object();
    if (before.is_object() && before.contains("nodes") && before["nodes"].is_object())
    {
        nodes = before["nodes"];
    }
    for (const auto& [id, place] : placed)
    {
        nodes["node:" + std::to_string(id)]["location"] = {{"x", place.first}, {"y", place.second}};
    }
    if (layout.contains("nodes") && layout["nodes"].is_object())
    {
        for (auto& [key, node] : layout["nodes"].items())
        {
            const nlohmann::json old = nodes.contains(key) ? nodes[key] : nlohmann::json();
            for (const char* length : NODE_LENGTHS)
            {
                const auto drawn = numberAt(node, length);
                if (!drawn)
                {
                    continue;
                }
                const auto known = numberAt(old, length);
                node[nlohmann::json::json_pointer(length)] =
                    known && canvasPx(*known, scale) == *drawn
                        ? *known : *drawn / static_cast<double>(scale);
            }
            nodes[key] = node;
        }
    }
    layout["nodes"] = nodes;
    if (layout.contains("view") && layout["view"].is_object())
    {
        layout["view"]["text_scale"] = scale;
    }
    return layout.dump();
}

std::string readWholeFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();  // empty when there is no file
}

} // namespace

NodeEditorWidget::~NodeEditorWidget()
{
    shutdown();
}

// ---------------------------------------------------------------------------
// SaveSettings / LoadSettings callbacks (AUDIT.md §H16 / FIXPLAN H1)
// ---------------------------------------------------------------------------
//
// imgui-node-editor's default SettingsFile path writes settings through
// ImGui-resident state at DestroyEditor time, which races with
// ImGui::DestroyContext in our shutdown sequence and SEGVs. By providing
// our own SaveSettings callback gated on m_isShuttingDown we:
//
//   1. Preserve runtime saves (node positions, pan/zoom, selection) —
//      every edit round-trips to disk immediately.
//   2. Swallow the final shutdown save so the teardown path cannot
//      dereference freed ImGui state.
//   3. Keep Load working normally; layout is restored on next launch.

// Free-function callbacks matching the library's ConfigSaveSettings /
// ConfigLoadSettings signatures exactly. Friends of NodeEditorWidget
// (see header) so they can read the widget's private members.
bool nodeEditorWidget_saveSettings(const char* data, size_t size,
                                    ed::SaveReasonFlags /*reason*/,
                                    void* userPointer)
{
    auto* self = static_cast<NodeEditorWidget*>(userPointer);
    if (!self) return true;
    if (self->m_isShuttingDown)
    {
        // Final save during DestroyEditor — suppress to avoid the race
        // with ImGui context teardown.
        return true;
    }
    self->m_layout = layoutWithSaved(self->m_layout, std::string(data, size), self->m_scale,
                                     self->m_placedNodes);
    self->m_placedNodes.clear();
    if (self->m_settingsFile.empty())
    {
        return true;  // caller disabled persistence
    }
    // Temp file, fsync, rename: a crash mid-save keeps the old layout
    // instead of leaving a truncated file (3D_E-1272).
    const AtomicWrite::Status status = AtomicWrite::writeFile(
        self->m_settingsFile, self->m_layout);
    if (status != AtomicWrite::Status::Ok
        && status != AtomicWrite::Status::DirFsyncFailed)
    {
        Logger::warning(std::string("[NodeEditor] Failed to write settings: ")
                        + self->m_settingsFile + " ("
                        + AtomicWrite::describe(status) + ")");
        return false;
    }
    // Merge — don't replace — the persisted-ids set with any new ids in the
    // payload we just wrote. Replacing would wipe the set on the first
    // pre-BeginNode save: the library serializes only nodes that are
    // present in m_Nodes (i.e. already referenced by BeginNode /
    // SetNodePosition), while m_Settings still holds the loaded layout.
    // A save fired at end-of-frame before the panel has rendered any
    // nodes would therefore write an empty "nodes" object and clear the
    // set we just populated from disk at initialize() time.
    const auto newlySeen =
        parsePersistedNodeIds(std::string(data, size));
    for (auto id : newlySeen)
    {
        self->m_persistedNodeIds.insert(id);
    }
    return true;
}

size_t nodeEditorWidget_loadSettings(char* data, void* userPointer)
{
    auto* self = static_cast<NodeEditorWidget*>(userPointer);
    if (!self) return 0;

    // The library calls twice: first with data==nullptr for the size, then
    // with a buffer of that size. The second call copies what the first made.
    if (data)
    {
        std::memcpy(data, self->m_loadCache.data(), self->m_loadCache.size());
        return self->m_loadCache.size();
    }
    self->m_loadCache = layoutForCanvas(self->m_layout, self->m_scale,
                                        ImVec2(self->m_canvasWidth, self->m_canvasHeight));
    return self->m_loadCache.size();
}

void NodeEditorWidget::initialize(const std::string& settingsFile)
{
    if (m_context)
    {
        return;
    }
    m_settingsFile = settingsFile;
    m_layout = m_settingsFile.empty() ? std::string() : readWholeFile(m_settingsFile);

    // Pre-populate the persisted-ids set from the settings file if it
    // exists. Used by hasPersistedPosition() so callers that seed fresh
    // graph layouts (ScriptEditorPanel's template loader) can skip nodes
    // whose positions were already restored by the library's LoadSettings
    // path — without this, force-applying template defaults would stomp
    // every user-dragged position on the next launch.
    m_persistedNodeIds = parsePersistedNodeIds(m_layout);

    createCanvas();
}

void NodeEditorWidget::createCanvas()
{
    m_scale = canvasScale();
    ed::Config cfg;
    // Route all persistence through our callbacks so we can suppress
    // the shutdown save (see nodeEditorWidget_saveSettings above).
    cfg.SettingsFile = nullptr;
    cfg.UserPointer = this;
    cfg.SaveSettings = &nodeEditorWidget_saveSettings;
    cfg.LoadSettings = &nodeEditorWidget_loadSettings;
    m_context = ed::CreateEditor(&cfg);
    ed::SetCurrentEditor(m_context);
    ed::GetStyle() = scaledCanvasStyle(m_scale);
    ed::SetCurrentEditor(nullptr);
}

void NodeEditorWidget::shutdown()
{
    if (m_context)
    {
        // Suppress the final SaveSettings call during DestroyEditor.
        // Any unsaved runtime edits have already round-tripped via the
        // SaveSettings callback fired by user interactions earlier.
        m_isShuttingDown = true;
        ed::DestroyEditor(m_context);
        m_context = nullptr;
        m_isShuttingDown = false;
    }
}

bool NodeEditorWidget::beginCanvas(const char* idName)
{
    if (!m_context)
    {
        return false;
    }
    if (canvasScale() != m_scale)
    {
        shutdown();
        createCanvas();
    }
    // ed::Begin() loads the layout, and takes all the room there is.
    const ImVec2 room = ImGui::GetContentRegionAvail();
    m_canvasWidth = room.x;
    m_canvasHeight = room.y;
    ed::SetCurrentEditor(m_context);
    ed::Begin(idName);
    return true;
}

void NodeEditorWidget::endCanvas()
{
    if (!m_context)
    {
        return;
    }
    ed::End();
    ed::SetCurrentEditor(nullptr);
}

void NodeEditorWidget::beginNode(uintptr_t nodeId)
{
    ed::BeginNode(static_cast<ed::NodeId>(nodeId));
}

void NodeEditorWidget::endNode()
{
    ed::EndNode();
}

void NodeEditorWidget::beginInputPin(uintptr_t pinId)
{
    ed::BeginPin(static_cast<ed::PinId>(pinId), ed::PinKind::Input);
}

void NodeEditorWidget::beginOutputPin(uintptr_t pinId)
{
    ed::BeginPin(static_cast<ed::PinId>(pinId), ed::PinKind::Output);
}

void NodeEditorWidget::endPin()
{
    ed::EndPin();
}

void NodeEditorWidget::link(uintptr_t linkId, uintptr_t fromPin, uintptr_t toPin)
{
    ed::Link(static_cast<ed::LinkId>(linkId),
             static_cast<ed::PinId>(fromPin),
             static_cast<ed::PinId>(toPin));
}

void NodeEditorWidget::setNodePosition(uintptr_t nodeId, float x, float y)
{
    // Down to a whole pixel at scale 1, where the library puts it at that scale.
    x = std::floor(x);
    y = std::floor(y);
    m_placedNodes[nodeId] = {x, y};
    ed::SetNodePosition(static_cast<ed::NodeId>(nodeId),
                        ImVec2(static_cast<float>(canvasPx(static_cast<double>(x), m_scale)),
                               static_cast<float>(canvasPx(static_cast<double>(y), m_scale))));
}

void NodeEditorWidget::navigateToContent(float duration)
{
    ed::NavigateToContent(duration);
}

bool NodeEditorWidget::hasPersistedPosition(uintptr_t nodeId) const
{
    return m_persistedNodeIds.count(nodeId) != 0;
}

} // namespace Vestige
