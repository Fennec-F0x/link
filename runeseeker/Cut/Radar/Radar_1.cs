// <copyright file="Radar.cs" company="PlaceholderCompany">
// Copyright (c) PlaceholderCompany. All rights reserved.
// </copyright>

namespace Radar
{
    using System;
    using System.Collections.Concurrent;
    using System.Collections.Generic;
    using System.IO;
    using System.Linq;
    using System.Numerics;
    using System.Threading;
    using System.Threading.Tasks;
    using Coroutine;
    using GameHelper;
    using GameHelper.CoroutineEvents;
    using GameHelper.Plugin;
    using GameHelper.RemoteEnums;
    using GameHelper.RemoteEnums.Entity;
    using GameHelper.RemoteObjects.Components;
    using Entity = GameHelper.RemoteObjects.States.InGameStateObjects.Entity;
    using GameHelper.Utils;
    using GameOffsets.Objects.States.InGameState;
    using ImGuiNET;
    using Newtonsoft.Json;
    using SkiaSharp;

    /// <summary>
    /// <see cref="Radar"/> plugin.
    /// </summary>
    public sealed partial class Radar : PCore<RadarSettings>
    {
        private const string TempleTgtPrefix = "Metadata/Terrain/Leagues/Incursion/Tiles/Features/Waygates/WaygateDevice";
        private const string LoathsomeMirePath =
            "Metadata/MiscellaneousObjects/Delirium/DeliriumShardSeethingChyme";
        private const string DeliriumShardBossPath =
            "Metadata/MiscellaneousObjects/Delirium/DeliriumShardBoss";

        // All campaign rune terrain tiles (e.g. GrimTangle_Runestones, and other
        // terrain variants) live under this folder; matching the prefix combines them all.
        private const string RunestoneTgtPrefix = "Metadata/Terrain/Leagues/Expedition/Tiles/CampaignRunes/";

        private readonly string delveChestStarting = "Metadata/Chests/DelveChests/";
        private readonly Dictionary<uint, string> delveChestCache = new();

        /// <summary>
        /// If we don't do this, user will be asked to
        /// setup the culling window everytime they open the game.
        /// </summary>
        private bool skipOneSettingChange = false;
        private bool isAddNewPOIHeaderOpened = false;
        private ActiveCoroutine? onMove;
        private ActiveCoroutine? onForegroundChange;
        private ActiveCoroutine? onGameClose;
        private ActiveCoroutine? onAreaChange;
        private IntPtr observedAreaInstanceAddress;
        private MapContent mapContent = new();
        private string observedAreaHash = string.Empty;

        private string currentAreaName = string.Empty;
        private EntityPois entityPois = new(null);
        private string tmpTileName = string.Empty;
        private string tmpDisplayName = string.Empty;
        private int tmpTgtSelectionCounter = 0;
        private string tmpTileFilter = string.Empty;
        private bool addTileForAllAreas = false;

        private double miniMapDiagonalLength = 0x00;

        private double largeMapDiagonalLength = 0x00;

        private IntPtr walkableMapTexture = IntPtr.Zero;
        private Vector2 walkableMapDimension = Vector2.Zero;
        private long nextMapTextureAttemptTime;
        private readonly Dictionary<string, Vector2> textHalfSizeCache = new(StringComparer.Ordinal);
        private readonly Dictionary<int, Vector2> poiIndexHalfSizeCache = new();

        // Pathfinding: cache computed paths and throttle recomputation
        private long nextPoiRecomputeTime = 0;
        private long nextPoiFullRecomputeTime = 0;
        private Dictionary<string, List<Vector2>?> poiPathCache = new();
        private Task? pendingPathTask = null;
        private readonly List<(string cacheKey, Vector2 gridPos)> poiSnapshot = new();

        // Entity pathfinding: cache and throttle for entity-icon-based paths
        private long nextEntityRecomputeTime = 0;
        private long nextEntityFullRecomputeTime = 0;
        private Dictionary<uint, List<Vector2>?> entityPathCache = new();
        private Task? pendingEntityPathTask = null;
        private readonly List<(uint entityId, string cacheKey, Vector2 gridPos, Vector4 color)> entityPathSnapshot = new();
        private readonly List<(string cacheKey, Vector2 gridPos, Vector4 color)> tileIconPathSnapshot = new();
        private Dictionary<string, List<Vector2>?> tileIconPathCache = new();

        // Static map objects (Abyss, strongboxes, supplies) remembered per map
        // instance. Fed by the awake-entity pass and a throttled scan of the game's larger-range
        // SleepingEntities map, so they appear well beyond the network bubble and persist once seen.
        private const int TrackedScanIntervalMs = 1000;
        private static bool IsSupplyDoodad(string path) =>
            path is "Metadata/MiscellaneousObjects/Doodad" or "Metadata/MiscellaneousObjects/Conquerors/Doodad_Conquerors";

        private const string SupplyModelPrefix = "Metadata/Terrain/Doodads/Leagues/Conquerors/Supplies/";
        private long nextSupplyScanTime;
        private long nextAbyssScanTime;
        private AbyssScatter abyssScatter = new();
        private readonly record struct TrackedNode(Vector2 GridPos, float Height, string Category, string IconKey)
        {
            public bool IsOpened { get; init; }
            public bool IsClosed { get; init; }
            public bool IsEstimate { get; init; }
        }

        private readonly Dictionary<string, ConcurrentDictionary<string, TrackedNode>> trackedNodesByArea = new();
        private ConcurrentDictionary<string, TrackedNode> trackedNodes = new();
        private long nextTrackedScanTime;
        private Task? pendingTrackedScanTask;

        // Sleeping markers only survive until the next scan, unlike cached static markers.
        private readonly record struct SleepingMarker(EntityNodeKey Key, Vector2 GridPos, float Height, string IconKey, string? Rewards = null);
        private volatile SleepingMarker[] sleepingMarkers = [];

        private string SettingPathname => Path.Join(this.DllDirectory, "config", "settings.txt");

        private string ImportantTgtPathName => Path.Join(this.DllDirectory, "important_tgt_files.txt");

        private string BossArenaTgtPathName => Path.Join(this.DllDirectory, "boss_arena_tgt_files.txt");

        private string StairsTgtPathName => Path.Join(this.DllDirectory, "stairs_tgt_files.txt");

        /// <inheritdoc/>
        public override void DrawSettings()
        {
            ImGui.TextWrapped(this.PluginText.T("settings.intro", "If your mini/large map icon are not working/visible. Open this " +
                "setting window, click anywhere on it and then hide this setting window. It will fix the issue."));
            ImGui.DragFloat(this.PluginText.Label("settings.large_map_fix", "Large Map Fix", "RadarLargeMapFix"), ref this.Settings.LargeMapScaleMultiplier, 0.001f, 0.1f, 2.0f);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.large_map_fix.tooltip", "This slider is for fixing large map (icons) offset. " +
                "You have to use it if you feel that LargeMap Icons " +
                "are moving while your player is moving. You only have " +
                "to find a value that works for you per game window resolution. " +
                "Basically, you don't have to change it unless you change your " +
                "game window resolution. Also, please contribute back, let me know " +
                "what resolution you use and what value works best for you. " +
                "This slider has no impact on mini-map icons. For windowed-full-screen " +
                "default value should be good enough. If you want to add precise value " +
                "(e.g. 0.137345) press CTRL + LMB"));
            ImGui.DragFloat(this.PluginText.Label("settings.large_map_x_offset", "Large Map X Offset", "RadarLargeMapXOffset"), ref this.Settings.LargeMapXOffset, 0.1f);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.large_map_x_offset.tooltip", "Adjusts only the large map overlay horizontally. Negative moves it left, positive moves it right."));
            ImGui.DragFloat(this.PluginText.Label("settings.large_map_y_offset", "Large Map Y Offset", "RadarLargeMapYOffset"), ref this.Settings.LargeMapYOffset, 0.1f);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.large_map_y_offset.tooltip", "Adjusts only the large map overlay vertically. Negative moves it up, positive moves it down."));
            ImGui.DragFloat(this.PluginText.Label("settings.mini_map_x_offset", "Mini Map X Offset", "RadarMiniMapXOffset"), ref this.Settings.MiniMapXOffset, 0.1f);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.mini_map_x_offset.tooltip", "Adjusts only the mini-map overlay horizontally. Negative moves it left, positive moves it right."));
            ImGui.DragFloat(this.PluginText.Label("settings.mini_map_zoom", "Mini Map Zoom", "RadarMiniMapZoom"), ref this.Settings.MiniMapZoomMultiplier, 0.001f, 0.01f, 3f, "%.3f");
            ImGuiHelper.ToolTip(this.PluginText.T("settings.mini_map_zoom.tooltip", "Controls how far mini-map icons sit from your character (the mini-map's effective zoom)."));

            ImGui.Checkbox(this.PluginText.Label("settings.auto_detect_coop", "Auto-Detect Local Co-op Mode", "RadarAutoDetectCoop"), ref this.Settings.AutoDetectCoopMode);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.auto_detect_coop.tooltip", "Automatically detects when you are playing local co-op in controller mode and adjusts map centering."));
            if (!this.Settings.AutoDetectCoopMode)
            {
                ImGui.Checkbox(this.PluginText.Label("settings.enable_coop_centering", "Enable Local Co-op Map Hack Centering", "RadarEnableCoopCentering"), ref this.Settings.EnableCoopMode);
                ImGuiHelper.ToolTip(this.PluginText.T("settings.enable_coop_centering.tooltip", "Centers the map/maphack on the midpoint of P1 and P2 when playing co-op."));
            }

            ImGui.Checkbox(this.PluginText.Label("settings.hide_hideout_town", "Hide Radar when in Hideout/Town", "RadarHideHideoutTown"), ref this.Settings.DrawWhenNotInHideoutOrTown);
            ImGui.Checkbox(this.PluginText.Label("settings.hide_background", "Hide Radar when game is in the background", "RadarHideBackground"), ref this.Settings.DrawWhenForeground);
            ImGui.Checkbox(this.PluginText.Label("settings.hide_paused", "Hide Radar when game is paused", "RadarHidePaused"), ref this.Settings.DrawWhenNotPaused);
            if (ImGui.Checkbox(this.PluginText.Label("settings.modify_culling_window", "Modify Large Map Culling Window", "RadarModifyCullingWindow"), ref this.Settings.ModifyCullWindow))
            {
                if (this.Settings.ModifyCullWindow)
                {
                    this.Settings.MakeCullWindowFullScreen = false;
                }
            }

            ImGui.TreePush("radar_culling_window");
            if (ImGui.Checkbox(this.PluginText.Label("settings.culling_fullscreen", "Make Culling Window Cover Whole Game", "RadarCullingFullscreen"), ref this.Settings.MakeCullWindowFullScreen))
            {
                this.Settings.ModifyCullWindow = !this.Settings.MakeCullWindowFullScreen;
                this.Settings.CullWindowPos = Vector2.Zero;
                this.Settings.CullWindowSize.X = Core.Process.WindowArea.Width;
                this.Settings.CullWindowSize.Y = Core.Process.WindowArea.Height;
            }

            if (ImGui.TreeNode(this.PluginText.Title("section.culling_advanced", "Culling window advance options", "RadarCullingAdvanced")))
            {
                ImGui.Checkbox(this.PluginText.Label("settings.draw_maphack_in_culling", "Draw maphack in culling window", "RadarDrawMaphackInCulling"), ref this.Settings.DrawMapInCull);
                ImGui.Checkbox(this.PluginText.Label("settings.draw_pois_in_culling", "Draw POIs in culling window", "RadarDrawPoisInCulling"), ref this.Settings.DrawPOIInCull);
                ImGui.TreePop();
            }

            ImGui.TreePop();
            ImGui.Separator();
            ImGui.NewLine();
            if (ImGui.Checkbox(this.PluginText.Label("settings.draw_area_map", "Draw Area/Zone Map (maphack)", "RadarDrawAreaMap"), ref this.Settings.DrawWalkableMap) &&
                !this.Settings.DrawWalkableMap)
            {
                this.RemoveMapTexture();
            }

            if (ImGui.ColorEdit4(this.PluginText.Label("settings.drawn_map_color", "Drawn Map Color", "RadarDrawnMapColor"), ref this.Settings.WalkableMapColor) &&
                this.walkableMapTexture != IntPtr.Zero)
            {
                this.RemoveMapTexture();
            }

            ImGui.Separator();
            ImGui.NewLine();
            ImGui.Checkbox(this.PluginText.Label("settings.show_terrain_poi", "Show terrain points of interest (A.K.A Terrain POI)", "RadarShowTerrainPoi"), ref this.Settings.ShowImportantPOI);
            ImGui.ColorEdit4(this.PluginText.Label("settings.terrain_poi_color", "Terrain POI text color", "RadarTerrainPoiColor"), ref this.Settings.POIColor);
            ImGui.Checkbox(this.PluginText.Label("settings.poi_background", "Add black background to Terrain POI text", "RadarPoiBackground"), ref this.Settings.EnablePOIBackground);
            ImGui.Checkbox(this.PluginText.Label("settings.show_straight_line", "Show Straight-Line Arrow to POIs", "RadarShowStraightLine"), ref this.Settings.ShowStraightLine);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.show_straight_line.tooltip", "Draws a straight line+arrow to each POI. Green = clear, Red = blocked."));
            ImGui.Checkbox(this.PluginText.Label("settings.show_smooth_path", "Show A* Smooth Path to POIs", "RadarShowSmoothPath"), ref this.Settings.ShowSmoothPath);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.show_smooth_path.tooltip", "Computes and draws the actual shortest walkable path (cyan)."));
            ImGui.DragFloat(this.PluginText.Label("settings.poi_path_thickness", "POI Path Thickness", "RadarPoiPathThickness"), ref this.Settings.DirectionLineThickness, 0.1f, 0.1f, 10.0f, "%.1f");
            ImGui.DragInt(this.PluginText.Label("settings.path_recompute_segments", "Path Recompute Segments", "RadarPathRecomputeSegments"), ref this.Settings.PathRecomputeSegments, 0.1f, 0, 20);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.path_recompute_segments.tooltip", "0 = full recompute every cycle. Set to 3-5 to only recompute the first few segments of a cached path, reusing the tail. Higher values = faster but paths may be slightly stale when the player moves."));
            ImGui.DragInt(this.PluginText.Label("settings.path_recompute_interval", "Path Recompute Interval (ms)", "RadarPathRecomputeInterval"), ref this.Settings.PathRecomputeIntervalMs, 1f, 5, 1000);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.path_recompute_interval.tooltip", "How often paths are recomputed. Lower = more responsive, higher = less CPU usage."));
            ImGui.DragInt(this.PluginText.Label("settings.full_recompute_interval", "Full Recompute Interval (ms)", "RadarFullRecomputeInterval"), ref this.Settings.PathFullRecomputeIntervalMs, 100f, 1000, 10000);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.full_recompute_interval.tooltip", "How often a full path recompute is forced, ignoring the segment-skip optimization. Ensures paths never get stuck stale."));
            this.isAddNewPOIHeaderOpened = ImGui.CollapsingHeader(this.PluginText.Title("section.add_modify_terrain_poi", "Add or Modify Terrain POI", "RadarAddModifyTerrainPoi"));
            if (this.isAddNewPOIHeaderOpened)
            {
                this.AddNewPOIWidget();
                this.ShowPOIWidget();
            }

            ImGui.Separator();
            ImGui.NewLine();
            ImGui.Checkbox(this.PluginText.Label("settings.map_content", "Show map content", "RadarMapContent"), ref this.Settings.ShowMapContent);
            if (this.Settings.ShowMapContent)
            {
                ImGui.DragFloat2(this.PluginText.Label("settings.content_offset", "Map content offset", "RadarContentOffset"), ref this.Settings.MapContentOffset, 1f);
                ImGui.SliderFloat(this.PluginText.Label("settings.content_size", "Map content icon size", "RadarContentSize"), ref this.Settings.MapContentSize, 20, 72);
            }

            ImGui.Checkbox(this.PluginText.Label("settings.hide_network_bubble", "Hide Entities outside the network bubble", "RadarHideNetworkBubble"), ref this.Settings.HideOutsideNetworkBubble);
            ImGui.Checkbox(this.PluginText.Label("settings.show_player_names", "Show Player Names", "RadarShowPlayerNames"), ref this.Settings.ShowPlayersNames);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.show_player_names.tooltip", "This button will not work while Player is in the Scourge."));
            ImGui.Checkbox(this.PluginText.Label("settings.path_window", "Show POI paths window", "RadarPathWindow"), ref this.Settings.ShowPathWindow);
            ImGui.Checkbox(this.PluginText.Label("settings.show_icon_paths", "Show Paths to Icons", "RadarShowIconPaths"), ref this.Settings.ShowEntityPaths);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.show_icon_paths.tooltip", "Global on/off for entity-icon pathing. Does not affect individual icon path settings."));
            ImGui.DragFloat(this.PluginText.Label("settings.icon_path_thickness", "Icon Path Thickness", "RadarIconPathThickness"), ref this.Settings.IconPathThickness, 0.1f, 0.1f, 10.0f, "%.1f");
            ImGui.Checkbox(this.PluginText.Label("settings.hide_reached_paths", "Hide reached paths for current map", "RadarHideReachedPaths"), ref this.Settings.HideReachedPaths);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.hide_reached_paths.tooltip", "When you get close to a path target (entity, terrain POI or tile), its path stops being drawn for the rest of the current map. Resets automatically on area change."));
            ImGui.Checkbox(this.PluginText.Label("settings.hide_runestone_socket", "Hide Runestone socket count when near", "RadarHideRunestoneSocket"), ref this.Settings.HideRunestoneSocketsWhenNear);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.hide_runestone_socket.tooltip", "When you get close to a Runestone Encounter, its socket-count label disappears for the rest of the map. Uses the Reached Distance below. Independent of 'Hide reached paths'."));
            ImGui.DragFloat(this.PluginText.Label("settings.runestone_socket_x_offset", "Runestone Socket X Offset", "RadarRunestoneSocketXOffset"), ref this.Settings.RunestoneSocketOffsetX, 0.5f);
            ImGui.DragFloat(this.PluginText.Label("settings.runestone_socket_y_offset", "Runestone Socket Y Offset", "RadarRunestoneSocketYOffset"), ref this.Settings.RunestoneSocketOffsetY, 0.5f);
            ImGuiHelper.ToolTip(this.PluginText.T("settings.runestone_socket_offset.tooltip", "Screen-pixel offset for the Runestone socket-count number."));
            ImGui.DragFloat(this.PluginText.Label("settings.reached_distance", "Reached Distance", "RadarReachedDistance"), ref this.Settings.ReachedPathDistance, 1f, 1f, 500f, "%.0f");
            ImGuiHelper.ToolTip(this.PluginText.T("settings.reached_distance.tooltip", "Grid distance at which a path target, Abyss node, or runestone counts as reached."));

            if (ImGui.Button(this.PluginText.Label("button.reset_reached_paths", "Reset Reached Paths", "RadarResetReachedPaths")))
            {
                this.areaPaths.Reached.Clear();
                this.areaPaths.Overrides.Clear();
                this.SavePathHistory();
                this.RequestPathRefresh();
            }

            ImGuiHelper.ToolTip(this.PluginText.T("button.reset_reached_paths.tooltip", "Show all paths, Abyss nodes, and runestone socket counts for the current map again."));
            if (ImGui.CollapsingHeader(this.PluginText.Title("section.icons_setting", "Icons Setting", "RadarIconsSetting")))
            {
                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.base_game", "BaseGame Icons"),
                    this.Settings.BaseIcons,
                    this.PluginText.T("icons.base_game.help", "Blockages icon can be set from Delve Icons category i.e. 'Blockage OR DelveWall'"),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.azmeri_spirits", "Azmeri Spirits"),
                    this.Settings.AzmeriSpiritIcons,
                    string.Empty,
                    this.PluginText);

                this.Settings.DrawPOIMonsterSettingToImGui(this.DllDirectory, this.PluginText);
                this.Settings.OtherImportantObjectsSettingToImGui(this.DllDirectory, this.PluginText);
                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.breach", "Breach Icons"),
                    this.Settings.BreachIcons,
                    this.PluginText.T("icons.breach.help", "Breach bosses are same as BaseGame Icons -> Unique Monsters."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.delirium", "Delirium Icons"),
                    this.Settings.DeliriumIcons,
                    string.Empty,
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.expedition", "Expedition Icons"),
                    this.Settings.ExpeditionIcons,
                    string.Empty,
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.temple", "Temple Icons"),
                    this.Settings.TempleIcons,
                    this.PluginText.T("icons.temple.help", "Icons for Incursion Waygate devices (Vaal Ruins)."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.expedition_marker", "Expedition Marker Icons"),
                    this.Settings.ExpeditionMarkerIcons,
                    this.PluginText.T("icons.expedition_marker.help", "Icons for expedition markers, keyed by MinimapIcon name. Set size to 0 to disable."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.expedition_model_marker", "Expedition Model Marker Icons"),
                    this.Settings.ExpeditionModelIcons,
                    this.PluginText.T("icons.expedition_model_marker.help", "Icons for expedition markers detected by their .ao model (works before detonation). " +
                    "Set size to 0 to disable."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.expedition_remnant", "Expedition Remnant Icons"),
                    this.Settings.ExpeditionRemnantIcons,
                    this.PluginText.T("icons.expedition_remnant.help", "Icons for expedition remnants with specific mods. Set size to 0 to disable."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.runestone", "Runestone Icons"),
                    this.Settings.RunestoneIcons,
                    this.PluginText.T("icons.runestone.help", "Icons for runestone encounters."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.essence", "Essence Icons"),
                    this.Settings.EssenceIcons,
                    this.PluginText.T("icons.essence.help", "Show crystals and paths until the encounter is activated."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.ritual", "Ritual Icons"),
                    this.Settings.RitualIcons,
                    this.PluginText.T("icons.ritual.help", "Icon for Ritual rune objects."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.abyss", "Abyss Icons"),
                    this.Settings.AbyssIcons,
                    this.PluginText.T("icons.abyss.help", "Dim pit icons are estimates. Radar hides closed pits and shows a path only to the nearest remaining pit."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.strongboxes", "Strongboxes"),
                    this.Settings.StrongboxIcons,
                    this.PluginText.T("icons.strongboxes.help", "Icons for specific Strongbox chests, matched by entity path."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.supplies", "Supplies"),
                    this.Settings.SuppliesIcons,
                    this.PluginText.T("icons.supplies.help", "Show supplies chests and their paths until opened."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.sekhemas", "Sekhemas"),
                    this.Settings.SekhemasIcons,
                    this.PluginText.T("icons.sekhemas.help", "Icons for Sanctum (Trial of the Sekhemas) objects."),
                    this.PluginText);

                this.Settings.DrawIconsSettingToImGui(
                    this.PluginText.T("icons.boss", "Boss Icons"),
                    this.Settings.BossIcons,
                    this.PluginText.T("icons.boss.help", "Icons for map boss arenas."),
                    this.PluginText);
            }
        }

        /// <inheritdoc/>
        public override void DrawUI()
        {
            this.UpdatePathHistory();
            var largeMap = Core.States.InGameStateObject.GameUi.LargeMap;
            var miniMap = Core.States.InGameStateObject.GameUi.MiniMap;
            var areaDetails = Core.States.InGameStateObject.CurrentWorldInstance.AreaDetails;
            if (this.Settings.ModifyCullWindow)
            {
                ImGui.SetNextWindowPos(largeMap.Center, ImGuiCond.Appearing);
                ImGui.SetNextWindowSize(new Vector2(400f), ImGuiCond.Appearing);
                ImGui.Begin(this.PluginText.Title("window.large_map_culling", "Large Map Culling Window", "RadarLargeMapCullingWindow"));
                ImGui.TextWrapped(this.PluginText.T("window.large_map_culling.help", "This is a culling window for the large map icons. " +
                                  "Any large map icons outside of this window will be hidden automatically. " +
                                  "Feel free to change the position/size of this window. " +
                                  "Once you are happy with the dimensions, double click this window. " +
                                  "You can bring this window back from the settings menu."));
                this.Settings.CullWindowPos = ImGui.GetWindowPos();
                this.Settings.CullWindowSize = ImGui.GetWindowSize();
                if (ImGui.IsWindowHovered() && ImGui.IsMouseDoubleClicked(ImGuiMouseButton.Left))
                {
                    this.Settings.ModifyCullWindow = false;
                }

                ImGui.End();
            }
            
            if (this.Settings.DrawWhenNotPaused && Core.States.GameCurrentState != GameStateTypes.InGameState)
            {
                return;
            }

            if (Core.States.GameCurrentState is not (GameStateTypes.InGameState or GameStateTypes.EscapeState))
            {
                return;
            }

            this.RefreshAreaIfIdentityChanged();

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            if (!currentAreaInstance.Player.TryGetComponent<Render>(out var playerRender))
            {
                return;
            }

            // Check the spawn position even if the UI or map is still hidden during entry.
            var playerGrid = playerRender.GridPosition;
            var trackingPos = new Vector2(playerGrid.X, playerGrid.Y);
            this.CollectPoiPaths(currentAreaInstance.TgtTilesLocations, trackingPos);

            if (this.Settings.DrawWhenForeground && !Core.Process.Foreground)
            {
                return;
            }

            if (this.Settings.DrawWhenNotInHideoutOrTown &&
                (areaDetails.IsHideout || areaDetails.IsTown))
            {
                return;
            }

            if (Core.States.InGameStateObject.GameUi.IsAnyLargePanelOpen)
            {
                return;
            }

            if (this.Settings.MakeCullWindowFullScreen)
            {
                this.Settings.CullWindowPos = Vector2.Zero;
                this.Settings.CullWindowSize.X = Core.Process.WindowArea.Size.Width;
                this.Settings.CullWindowSize.Y = Core.Process.WindowArea.Size.Height;
            }

            var trackingHeight = playerRender.TerrainHeight;

            var content = this.Settings.ShowMapContent && !areaDetails.IsHideout && !areaDetails.IsTown
                ? this.mapContent : null;
            this.mapContent.Breaches.Clear();
            this.mapContent.Essences.Clear();
            // The Breach path also needs the preload signal when the summary is hidden.
            this.mapContent.ReadArea(currentAreaInstance, RunestoneTgtPrefix);

            // Remember static entities before path collection, even when neither map is visible.
            var findPois = this.Settings.ShowImportantPOI && this.entityPois.HasMissing;
            var suppliesEnabled = this.Settings.SuppliesIcons.TryGetValue(RadarSettings.SuppliesChestKey, out var suppliesIcon) && suppliesIcon.Draw;
            Entity? playerOther = null;
            foreach (var entry in currentAreaInstance.AwakeEntities)
            {
                var entity = entry.Value;
                if (findPois)
                {
                    this.entityPois.Observe(entity);
                }

                if (entity.IsValid && (content != null || MapContent.IsBreachTarget(entity.Path) || entity.Path == MapContent.EssencePath))
                {
                    this.mapContent.Observe(entity);
                }

                if (entity.EntitySubtype == EntitySubtypes.PlayerOther)
                {
                    playerOther ??= entity;
                }
                else if (entity.IsValid && entity.Path.Contains("AbyssFinalNodeBase", StringComparison.Ordinal) &&
                         entity.TryGetComponent<Render>(out var pitRender))
                {
                    ObservePit(this.trackedNodes, entity, pitRender);
                }
                else if (entity.EntitySubtype == EntitySubtypes.SuppliesChest &&
                         entity.TryGetComponent<Render>(out var suppliesRender))
                {
                    ObserveSupplyOpening(this.trackedNodes, entity, suppliesRender);
                }
            }

            if (this.IsLocalCoopActive(playerRender, playerOther != null))
            {
                if (playerOther != null && playerOther.TryGetComponent<Render>(out var pOtherRender))
                {
                    trackingPos = (trackingPos + new Vector2(pOtherRender.GridPosition.X, pOtherRender.GridPosition.Y)) / 2f;
                    trackingHeight = (trackingHeight + pOtherRender.TerrainHeight) / 2f;
                }
            }

            foreach (var marker in this.sleepingMarkers)
            {
                if (marker.IconKey == "Essence")
                {
                    if (!this.Settings.HideOutsideNetworkBubble &&
                        (!currentAreaInstance.AwakeEntities.TryGetValue(marker.Key, out var awake) || !awake.IsValid))
                    {
                        this.mapContent.ObserveEssence(marker.Key.id, marker.GridPos, marker.Height, marker.Rewards);
                    }
                }
                else if (MapContent.IsBreachTarget(marker.IconKey))
                {
                    if (!this.Settings.HideOutsideNetworkBubble)
                    {
                        this.mapContent.ObserveBreach(marker.GridPos, marker.Height, marker.IconKey == MapContent.BreachStabiliserPath);
                    }
                }
                else
                {
                    content?.ObserveSpirit(marker.IconKey, marker.Key.id);
                }
            }

            if (this.mapContent.BreachPreview is { } preview)
            {
                var heights = currentAreaInstance.GridHeightData;
                var height = (uint)preview.Y < heights.Length && (uint)preview.X < heights[(int)preview.Y].Length
                    ? heights[(int)preview.Y][(int)preview.X] : 0f;
                this.mapContent.Breaches[preview] = height;
            }

            this.CollectEntityPaths();
            this.RebuildEntityPaths();
            this.RebuildTrackedNodes(suppliesEnabled);
            if (content != null && !Core.States.InGameStateObject.GameUi.WorldMapPanel.IsVisible)
            {
                content.Draw(this.Settings, this.PluginText);
            }

            var drawLargeMap = largeMap.IsVisible && !Core.States.InGameStateObject.GameUi.WorldMapPanel.IsVisible;
            if (drawLargeMap || miniMap.IsVisible)
            {
                this.EnsureMapTexture();
            }

            if (drawLargeMap)
            {
                if (this.largeMapDiagonalLength <= 0)
                {
                    this.UpdateLargeMapDetails();
                }

                var largeMapRealCenter = largeMap.Center + largeMap.Shift + largeMap.DefaultShift;
                // Calibrated biases baked in so LargeMapXOffset/LargeMapYOffset default to 0.
                const float LargeMapXBias = 0.6f;
                const float LargeMapYBias = 0.3f;
                largeMapRealCenter.X += LargeMapXBias + this.Settings.LargeMapXOffset;
                largeMapRealCenter.Y += LargeMapYBias + this.Settings.LargeMapYOffset;
                // Scale factor calibrated so LargeMapScaleMultiplier = 1.0 produces correct placement.
                const float LargeMapScaleBaseline = 0.187812f;
                var largeMapModifiedZoom = this.Settings.LargeMapScaleMultiplier * largeMap.Zoom * LargeMapScaleBaseline;
                Helper.DiagonalLength = this.largeMapDiagonalLength;
                Helper.Scale = largeMapModifiedZoom;
                ImGui.SetNextWindowPos(this.Settings.CullWindowPos);
                ImGui.SetNextWindowSize(this.Settings.CullWindowSize);
                ImGui.SetNextWindowBgAlpha(0f);
                ImGui.PushStyleVar(ImGuiStyleVar.WindowBorderSize, 0f);
                ImGui.Begin(this.PluginText.Title("window.large_map_culling", "Large Map Culling Window", "RadarLargeMapCullingWindow"), ImGuiHelper.TransparentWindowFlags);
                ImGui.PopStyleVar();
                this.DrawLargeMap(largeMapRealCenter, trackingPos, trackingHeight);
                this.DrawTgtFiles(largeMapRealCenter, trackingPos, trackingHeight);
                this.DrawDirectionLines(largeMapRealCenter, trackingPos, trackingHeight);
                this.DrawTgtIcons(largeMapRealCenter, trackingPos, trackingHeight, largeMapModifiedZoom * 5f);
                this.DrawMapIcons(largeMapRealCenter, trackingPos, trackingHeight, largeMapModifiedZoom * 5f);
                this.DrawEntityPaths(largeMapRealCenter, trackingPos, trackingHeight);
                ImGui.End();
            }

            if (miniMap.IsVisible)
            {
                if (this.miniMapDiagonalLength <= 0)
                {
                    this.UpdateMiniMapDetails();
                }

                Helper.DiagonalLength = this.miniMapDiagonalLength;
                // Calibrated baseline baked in so MiniMapZoomMultiplier = 1.0 produces correct placement.
                const float MiniMapZoomBaseline = 0.748f;
                Helper.Scale = miniMap.Zoom * this.Settings.MiniMapZoomMultiplier * MiniMapZoomBaseline;
                var miniMapCenter = miniMap.Position +
                    (miniMap.Size / 2) +
                    miniMap.DefaultShift +
                    miniMap.Shift;
                // Calibrated X bias baked in so MiniMapXOffset defaults to 0.
                const float MiniMapXBias = -5f;
                miniMapCenter.X += MiniMapXBias + this.Settings.MiniMapXOffset;
                ImGui.SetNextWindowPos(miniMap.Position);
                ImGui.SetNextWindowSize(miniMap.Size);
                ImGui.SetNextWindowBgAlpha(0f);
                ImGui.PushStyleVar(ImGuiStyleVar.WindowBorderSize, 0f);
                ImGui.Begin("###minimapRadar", ImGuiHelper.TransparentWindowFlags);
                ImGui.PopStyleVar();
                this.DrawLargeMap(miniMapCenter, trackingPos, trackingHeight, true);
                this.DrawTgtFiles(miniMapCenter, trackingPos, trackingHeight, true);
                this.DrawDirectionLines(miniMapCenter, trackingPos, trackingHeight, true);
                this.DrawTgtIcons(miniMapCenter, trackingPos, trackingHeight, miniMap.Zoom);
                this.DrawMapIcons(miniMapCenter, trackingPos, trackingHeight, miniMap.Zoom);
                this.DrawEntityPaths(miniMapCenter, trackingPos, trackingHeight, true);
                ImGui.End();
            }

            if (this.Settings.ShowPathWindow && (drawLargeMap || miniMap.IsVisible))
            {
                this.DrawPathWindow();
            }
        }

        /// <inheritdoc/>
        public override void OnDisable()
        {
            this.onMove?.Cancel();
            this.onForegroundChange?.Cancel();
            this.onGameClose?.Cancel();
            this.onAreaChange?.Cancel();
            this.onMove = null;
            this.onForegroundChange = null;
            this.onGameClose = null;
            this.onAreaChange = null;
            this.CleanUpRadarPluginCaches();
        }

        /// <inheritdoc/>
        public override void OnEnable(bool isGameOpened)
        {
            if (!isGameOpened)
            {
                this.skipOneSettingChange = true;
            }

            if (File.Exists(this.SettingPathname))
            {
                var content = File.ReadAllText(this.SettingPathname);
                this.Settings = JsonConvert.DeserializeObject<RadarSettings>(content) ?? new RadarSettings();
            }

            if (File.Exists(this.ImportantTgtPathName))
            {
                var tgtfiles = File.ReadAllText(this.ImportantTgtPathName);
                this.Settings.ImportantTgts = JsonConvert.DeserializeObject
                    <Dictionary<string, Dictionary<string, string>>>(tgtfiles)
                    ?? new Dictionary<string, Dictionary<string, string>>();
            }

            if (File.Exists(this.BossArenaTgtPathName))
            {
                var bossfiles = File.ReadAllText(this.BossArenaTgtPathName);
                this.Settings.BossArenaTgts = JsonConvert.DeserializeObject
                    <Dictionary<string, string>>(bossfiles) ?? new Dictionary<string, string>();
            }

            if (File.Exists(this.StairsTgtPathName))
            {
                var stairsfiles = File.ReadAllText(this.StairsTgtPathName);
                this.Settings.StairsTgts = JsonConvert.DeserializeObject
                    <Dictionary<string, string>>(stairsfiles) ?? new Dictionary<string, string>();
            }

            this.Settings.AddDefaultIcons(this.DllDirectory);
            this.IndexPathIcons();
            this.LoadPathHistory();

            this.onMove = CoroutineHandler.Start(this.OnMove());
            this.onForegroundChange = CoroutineHandler.Start(this.OnForegroundChange());
            this.onGameClose = CoroutineHandler.Start(this.OnClose());
            this.onAreaChange = CoroutineHandler.Start(this.ClearCachesAndUpdateAreaInfo());
            if (isGameOpened)
            {
                this.SwitchReachedPathsToCurrentArea();
            }
        }

        /// <inheritdoc/>
        public override void SaveSettings()
        {
            this.SavePathHistory();
            Directory.CreateDirectory(Path.GetDirectoryName(this.SettingPathname) ?? string.Empty);
            var settingsData = JsonConvert.SerializeObject(this.Settings, Formatting.Indented);
            File.WriteAllText(this.SettingPathname, settingsData);

            if (this.Settings.ImportantTgts.Count > 0)
            {
                var tgtfiles = JsonConvert.SerializeObject(
                    this.Settings.ImportantTgts, Formatting.Indented);
                File.WriteAllText(this.ImportantTgtPathName, tgtfiles);
            }

            if (this.Settings.BossArenaTgts.Count > 0)
            {
                var bossfiles = JsonConvert.SerializeObject(
                    this.Settings.BossArenaTgts, Formatting.Indented);
                File.WriteAllText(this.BossArenaTgtPathName, bossfiles);
            }

            if (this.Settings.StairsTgts.Count > 0)
            {
                var stairsfiles = JsonConvert.SerializeObject(
                    this.Settings.StairsTgts, Formatting.Indented);
                File.WriteAllText(this.StairsTgtPathName, stairsfiles);
            }
        }

        private void DrawLargeMap(
            Vector2 mapCenter,
            Vector2 trackingPos,
            float trackingHeight,
            bool forceWindowDrawList = false)
        {
            if (!this.Settings.DrawWalkableMap)
            {
                return;
            }

            if (this.walkableMapTexture == IntPtr.Zero)
            {
                return;
            }

            var rectf = new System.Drawing.RectangleF(
                -trackingPos.X,
                -trackingPos.Y,
                this.walkableMapDimension.X,
                this.walkableMapDimension.Y);

            var p1 = Helper.DeltaInWorldToMapDelta(
                new Vector2(rectf.Left, rectf.Top), -trackingHeight);
            var p2 = Helper.DeltaInWorldToMapDelta(
                new Vector2(rectf.Right, rectf.Top), -trackingHeight);
            var p3 = Helper.DeltaInWorldToMapDelta(
                new Vector2(rectf.Right, rectf.Bottom), -trackingHeight);
            var p4 = Helper.DeltaInWorldToMapDelta(
                new Vector2(rectf.Left, rectf.Bottom), -trackingHeight);
            p1 += mapCenter;
            p2 += mapCenter;
            p3 += mapCenter;
            p4 += mapCenter;

            if (forceWindowDrawList || this.Settings.DrawMapInCull)
            {
                ImGui.GetWindowDrawList().AddImageQuad(this.walkableMapTexture, p1, p2, p3, p4);
            }
            else
            {
                ImGui.GetBackgroundDrawList().AddImageQuad(this.walkableMapTexture, p1, p2, p3, p4);
            }
        }

        private void DrawTgtFiles(
            Vector2 mapCenter,
            Vector2 trackingPos,
            float trackingHeight,
            bool forceWindowDrawList = false)
        {
            var col = ImGuiHelper.Color(
                (uint)(this.Settings.POIColor.X * 255),
                (uint)(this.Settings.POIColor.Y * 255),
                (uint)(this.Settings.POIColor.Z * 255),
                (uint)(this.Settings.POIColor.W * 255));

            ImDrawListPtr fgDraw;
            if (forceWindowDrawList || this.Settings.DrawPOIInCull)
            {
                fgDraw = ImGui.GetWindowDrawList();
            }
            else
            {
                fgDraw = ImGui.GetBackgroundDrawList();
            }

            var currentAreaInstance = Core.States.InGameStateObject.CurrentAreaInstance;
            var pPos = trackingPos;
            var clipMin = ImGui.GetWindowPos();
            var clipMax = clipMin + ImGui.GetWindowSize();

            void drawString(string text, Vector2 location, Vector2 stringImGuiSize, bool drawBackground)
            {
                float height = 0;
                if (location.X < currentAreaInstance.GridHeightData[0].Length &&
                    location.Y < currentAreaInstance.GridHeightData.Length)
                {
                    height = currentAreaInstance.GridHeightData[(int)location.Y][(int)location.X];
                }

                var fpos = Helper.DeltaInWorldToMapDelta(
                    location - pPos, -trackingHeight + height);
                var textMin = mapCenter + fpos - stringImGuiSize;
                var textMax = mapCenter + fpos + stringImGuiSize;
                if (textMax.X < clipMin.X || textMin.X > clipMax.X || textMax.Y < clipMin.Y || textMin.Y > clipMax.Y)
                {
                    return;
                }

                if (drawBackground)
                {
                    fgDraw.AddRectFilled(
                        textMin,
                        textMax,
                        ImGuiHelper.Color(0, 0, 0, 200));
                }

