#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <algorithm>
#include <cmath>
#include "imgui/imgui.h"

namespace Atlas2Plugin {

    struct GridPoint {
        int X = 0;
        int Y = 0;
        bool operator==(const GridPoint& o) const { return X == o.X && Y == o.Y; }
        bool operator<(const GridPoint& o) const { return X != o.X ? X < o.X : Y < o.Y; }
    };

    struct GridPointHash {
        size_t operator()(const GridPoint& p) const noexcept {
            return (static_cast<size_t>(static_cast<uint32_t>(p.X)) << 32) ^ static_cast<uint32_t>(p.Y);
        }
    };

    enum class NodeState : uint16_t {
        None = 0,
        AccessibleNow = 1,
        CompletedBase = 2
    };

    struct BiomeInfo {
        std::string Label;
        ImVec4 BorderColor{ 1.f, 1.f, 1.f, 1.f };
        bool Show = true;
    };

    struct ContentInfo {
        std::string Label;
        std::string Abbrev;
        ImVec4 BackgroundColor{ 0.f, 0.f, 0.f, 0.85f };
        ImVec4 FontColor{ 1.f, 1.f, 1.f, 1.f };
        bool IsFlag = false;
        bool Show = true;
    };

    struct ContentOverride {
        std::optional<ImVec4> BackgroundColor;
        std::optional<ImVec4> BorderColor;
        std::optional<ImVec4> FontColor;
        std::optional<bool> Show;
        std::string Abbrev;
    };

    struct MapGroupSettings {
        std::string Name;
        bool Enabled = true;
        ImVec4 BackgroundColor{ 0.f, 0.f, 0.f, 0.85f };
        ImVec4 FontColor{ 1.f, 1.f, 1.f, 1.f };
        bool DrawPath = false;
        int MaxHops = 15;
        std::string BuiltInKey;
        std::map<std::string, bool> BuiltInTargets;
        std::vector<std::string> Maps;
        char MapNameInput[256] = { 0 };
    };


    struct NodeData {
        int Index = -1;
        uintptr_t Address = 0;
        uintptr_t ExtraAddress = 0;
        GridPoint GridPosition;
        std::vector<GridPoint> ConnectedGridPositions;
        std::string InternalId;
        std::string MapName;
        uint8_t BiomeId = 0;
        NodeState State = NodeState::None;
        uint32_t Flags = 0;
        uint32_t Marker = 0;
        int BadgeCount = 0;
        std::vector<std::string> RawContents;
        std::vector<std::string> ContentDisplay;
        std::vector<std::string> ContentDisplayAll;
        std::vector<std::string> ContentIcons;
        std::string Type = "normal";
        std::vector<std::string> Tags;
        bool Drawable = false;
    };


    struct RitualRow {
        int Row = 0; int W = 0; int Cond = 0; int Stat = 0; std::string Text;
    };

    struct PlannerChain {
        std::string Key;
        std::vector<GridPoint> Nodes;
        std::vector<std::string> ShortMods, ShortMods2;
        std::string PathLine, ModsLine;
        int Weight = 0;
    };

    struct Atlas2Settings {
        ImVec4 DefaultBackgroundColor{ 0.f, 0.f, 0.f, 0.85f };
        ImVec4 DefaultFontColor{ 1.f, 1.f, 1.f, 1.f };
        bool ControllerMode = false;
        char SearchQuery[256] = { 0 };
        int CategorySettingsVersion = 10;

        ImVec4 CorruptedNexusPathColor{ 0.45f, 0.f, 0.f, 1.f };
        ImVec4 RitualPathColor{ 64.f / 255.f, 0.f, 244.f / 255.f, 1.f };

        bool HideCompletedMaps = true, HideNotAccessibleMaps = false, ShowAtlasGraph = false;
        bool FilterGraphWithMaps = true;
        ImVec4 AtlasGraphLineColor{ 1.f, 1.f, 1.f, 0.35f };
        float AtlasGraphOffsetX = -10.f, AtlasGraphOffsetY = -5.f;

        bool ShowUnchartedLeylines = false;
        ImVec4 UnchartedLeylineColor{ 0.2f, 0.85f, 1.f, 0.9f };
        float UnchartedLeylineThickness = 10.f;
        bool ShowShipsInFog = false;
        float ShipIconSize = 46.f;

        bool ShowRitualPrediction = false, LogRitualRolls = false, ShowRitualPlanner = true;
        std::string RitualRewardFilter;
        float RitualPlannerFontScale = 1.f;
        int RitualRewardWeightsVersion = 3;
        std::map<std::string, int> RitualRewardWeights;

        bool ShowMapBadges = true, ShowMapCounts = false, ShowContent = true, ShowNodeIndex = false, ShowContentIcons = false;
        float ContentIconSize = 48.f;
        bool ShowContentDebug = false, ShowBiomeBorder = true;
        float BiomeBorderThickness = 2.5f, PathLineThickness = 6.f;

        float BaseWidth = 1920.f, BaseHeight = 1080.f;
        ImVec2 AnchorNudge{ -8.5f, 45.f };
        float ScaleMultiplier = 0.5f;

        std::vector<MapGroupSettings> MapGroups;
        char GroupNameInput[256] = { 0 };
        std::map<std::string, ContentOverride> ContentOverrides;
        std::map<uint8_t, ContentOverride> BiomeOverrides;

        void InitDefaults();
    };

    inline void Atlas2Settings::InitDefaults() {
        MapGroups.clear();

        MapGroupSettings searchGroup;
        searchGroup.Name = "Search";
        searchGroup.BuiltInKey = "search";
        searchGroup.Enabled = true;
        searchGroup.FontColor = { 1.f, 1.f, 1.f, 1.f };
        searchGroup.BackgroundColor = { 0.f, 0.f, 0.f, 0.85f };
        searchGroup.BuiltInTargets["Current search query"] = true;
        searchGroup.DrawPath = true;
        MapGroups.push_back(std::move(searchGroup));

        MapGroupSettings nexusGroup;
        nexusGroup.Name = "Corrupted Nexus";
        nexusGroup.BuiltInKey = "corrupted_nexus";
        nexusGroup.Enabled = true;
        nexusGroup.FontColor = { 0.45f, 0.f, 0.f, 1.f };
        nexusGroup.BuiltInTargets["Corrupted Nexus content"] = true;
        nexusGroup.DrawPath = true;
        MapGroups.push_back(std::move(nexusGroup));

        MapGroupSettings mirrorGroup;
        mirrorGroup.Name = "Grand Mirror";
        mirrorGroup.BuiltInKey = "grand_mirror";
        mirrorGroup.Enabled = true;
        mirrorGroup.FontColor = { 0.f, 170.f / 255.f, 1.f, 1.f };
        mirrorGroup.BuiltInTargets["Grand Mirror content"] = true;
        mirrorGroup.DrawPath = true;
        MapGroups.push_back(std::move(mirrorGroup));
    }

} // namespace Atlas2Plugin
