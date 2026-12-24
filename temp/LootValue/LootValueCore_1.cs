// <copyright file="LootValueCore.cs" company="None">
// Copyright (c) None. All rights reserved.
// </copyright>

namespace LootValue
{
    using System;
    using System.Collections.Generic;
    using System.Globalization;
    using System.IO;
    using System.Linq;
    using System.Numerics;
    using System.Reflection;
    using System.Text.RegularExpressions;
    using GameHelper;
    using GameHelper.Plugin;
    using GameHelper.RemoteEnums;
    using GameHelper.RemoteObjects.Components;
    using GameHelper.RemoteObjects.States.InGameStateObjects;
    using GameHelper.RemoteObjects.UiElement;
    using GameOffsets.Objects.UiElement;
    using ImGuiNET;
    using Newtonsoft.Json;
    using Newtonsoft.Json.Linq;

    /// <summary>
    ///     LootValue plugin — prices ground, stash, inventory, Ritual reward, and Currency Exchange items.
    ///     Unidentified uniques are revealed by name via their icon art.
    /// </summary>
    public sealed class LootValueCore : PCore<LootValueSettings>
    {
        /// <inheritdoc/>
        public override IReadOnlyCollection<string> ConflictsWith => new[] { "RitualHelper" };

        /// <inheritdoc/>
        public override int ConflictPriority => 100;

        private const string ItemPathPrefix = "Metadata/Items";
        private const string PreviousDefaultLeague = "Forbidden Rites";
        private const int CurrentLeagueMigrationVersion = 2;
        // PoE 0.5.5 shifted the UiElement tail (including the slot item pointer) by -0x18.
        private const int UiElementItemAddressOffset = 0x4E0;
        private static readonly int[] CurrencyExchangeRootPath = { 114, 20, 6 };
        // Buy or Sell window, tab host, active page, item grid.
        private static ReadOnlySpan<int> ShopGridPath => [86, 7, 1, 0, 0];
        private static readonly int[] RitualRewardGridPath = { 80, 13 };

        private readonly List<LootLabel> cachedLabels = new();
        private readonly Dictionary<uint, Tracked> trackWorld = new();
        private DateTime nextRecomputeUtc = DateTime.MinValue;

        private readonly List<string> diagSamples = new();
        private string diagSummary = string.Empty;
        private DateTime nextDiagUtc = DateTime.MinValue;

        // Loot-tag mode (anchors chips to the game's loot labels via a throttled UI-tree scan).
        private readonly List<TagChip> cachedTagChips = new();
        private readonly Dictionary<IntPtr, Tracked> trackTag = new();
        private DateTime nextTagScanUtc = DateTime.MinValue;
        private object? handleObj;
        private object? uiParentsObj;
        private MethodInfo? readUiOffsetMethod;
        private MethodInfo? readStdVectorMethod;
        private MethodInfo? readIntPtrMethod;
        private readonly Dictionary<string, List<int>> groundDropsByName = new(StringComparer.OrdinalIgnoreCase);
        private SlotScanReport leftSlotReport = new(IntPtr.Zero);
        private SlotScanReport rightSlotReport = new(IntPtr.Zero);
        private SlotScanReport ritualSlotReport = new(IntPtr.Zero);
        private SlotScanReport shopSlotReport = new(IntPtr.Zero);
        private List<SlotInfo> cachedLeftSlots = new();
        private List<SlotInfo> cachedRightSlots = new();
        private List<SlotInfo> cachedRitualSlots = new();
        private List<SlotInfo> cachedShopSlots = new();
        private IntPtr cachedLeftPanelAddress;
        private IntPtr cachedRightPanelAddress;
        private IntPtr cachedRitualGridAddress;
        private IntPtr cachedShopGridAddress;
        private string cachedLeftTotalText = string.Empty;
        private Vector2 cachedLeftTotalAnchor;
        private bool hasLeftTotalAnchor;
        private DateTime nextSlotScanUtc = DateTime.MinValue;
        private readonly List<ExchangePriceLabel> cachedExchangeLabels = new();
        private DateTime nextExchangeScanUtc = DateTime.MinValue;
        private bool showRuneshapeSummary = true;
        private bool runeshapeWindowOpen;
        private string runeshapeSearch = string.Empty;
        private IntPtr lastRuneshapeAreaAddress;
        private DateTime lastRuneshapePriceStamp = DateTime.MinValue;
        private List<PricedRuneRow> cachedRuneshapeRows = new();

        private readonly List<RuneStoneSection> cachedRuneshapeStones = new();
        private DateTime nextRuneshapeStoneScanUtc = DateTime.MinValue;

        private bool showRuneshapePanelPrices = true;
        private DateTime nextRuneshapePanelScanUtc = DateTime.MinValue;
        private IntPtr cachedRuneshapePanelAddress;
        private Vector2 cachedRuneshapeClipMin;
        private Vector2 cachedRuneshapeClipMax;
        private readonly List<RuneshapeOverlay.PanelPriceLabel> cachedRuneshapePanelLabels = new();
        private float runeshapeMinPrice;
        private long nextRuneshapeScanTick;
        private long nextRuneshapePanelScanTick;
        private string lastRuneshapeAreaHash = string.Empty;




        private string SettingPathname => Path.Join(this.DllDirectory, "config", "settings.txt");

        /// <inheritdoc/>
        public override void OnEnable(bool isGameOpened)
        {
            var shouldMigrateStashSettings = true;
            var shouldSaveSettings = false;
            if (File.Exists(this.SettingPathname))
            {
                try
                {
                    var settingsJson = File.ReadAllText(this.SettingPathname);
                    shouldMigrateStashSettings = JObject.Parse(settingsJson)[nameof(LootValueSettings.ShowStashOverlay)] == null;
                    this.Settings = JsonConvert.DeserializeObject<LootValueSettings>(settingsJson) ?? new LootValueSettings();
                }
                catch (Exception ex)
                {
                    Console.WriteLine($"[LootValue] Failed to load settings: {ex.Message}");
                    this.Settings = new LootValueSettings();
                }
            }

            shouldSaveSettings |= this.TryMigrateLeagueDefault();
            shouldSaveSettings |= shouldMigrateStashSettings && this.TryMigrateStashValueSettings();
            if (shouldSaveSettings)
            {
                this.SaveSettings();
            }

            PoeNinjaPriceFetcher.Configure(this.Settings.PriceSource, this.Settings.League ?? string.Empty, this.Settings.RefreshIntervalMin);
            PoeNinjaPriceFetcher.Initialize(this.DllDirectory);
            //RuneshapeOverlay.LoadCatalog(this.DllDirectory);
            //this.runeshapeMinPrice = RuneshapeOverlay.InitMinPrice(this.DllDirectory);
            this.lastRuneshapeAreaAddress = IntPtr.Zero;
            this.lastRuneshapePriceStamp = DateTime.MinValue;
            this.cachedRuneshapeRows.Clear();
        }

        private bool TryMigrateLeagueDefault()
        {
            if (this.Settings.LeagueMigrationVersion >= CurrentLeagueMigrationVersion)
            {
                return false;
            }

            var wasDefault = string.Equals(this.Settings.League, PreviousDefaultLeague, StringComparison.OrdinalIgnoreCase) ||
                (this.Settings.LeagueMigrationVersion == null && string.Equals(this.Settings.League, "Runes of Aldur", StringComparison.OrdinalIgnoreCase));
            if (wasDefault)
            {
                this.Settings.League = LootValueSettings.DefaultLeague;
            }

            this.Settings.LeagueMigrationVersion = CurrentLeagueMigrationVersion;
            return true;
        }

        private bool TryMigrateStashValueSettings()
        {
            var pluginsDirectory = Directory.GetParent(this.DllDirectory)?.FullName;
            if (pluginsDirectory == null) return false;

            foreach (var pluginName in new[] { "StashValueByZx0", "StashValue" })
            {
                var legacyPath = Path.Join(pluginsDirectory, pluginName, "config", "settings.txt");
                if (!File.Exists(legacyPath)) continue;

                try
                {
                    var legacy = JObject.Parse(File.ReadAllText(legacyPath));
                    this.Settings.ShowStashOverlay = legacy.Value<bool?>("ShowOverlay") ?? this.Settings.ShowStashOverlay;
                    this.Settings.ShowInventoryOverlay = legacy.Value<bool?>("ShowInventoryOverlay") ?? this.Settings.ShowInventoryOverlay;
                    this.Settings.HideSlotPricesOnHover = legacy.Value<bool?>("HidePriceOnHover") ?? this.Settings.HideSlotPricesOnHover;
                    this.Settings.ShowSlotDebugInfo = legacy.Value<bool?>("ShowDebugInfo") ?? this.Settings.ShowSlotDebugInfo;
                    this.Settings.SlotFontScale = legacy.Value<float?>("PriceFontScale") ?? this.Settings.SlotFontScale;
                    this.Settings.SlotOffsetX = legacy.Value<float?>("PriceOffsetX") ?? this.Settings.SlotOffsetX;
                    this.Settings.SlotOffsetY = legacy.Value<float?>("PriceOffsetY") ?? this.Settings.SlotOffsetY;
                    return true;
                }
                catch (Exception ex)
                {
                    Console.WriteLine($"[LootValue] Failed to migrate {pluginName} settings: {ex.Message}");
                }
            }

            return false;
        }

        /// <inheritdoc/>
        public override void OnDisable()
        {
            this.cachedLabels.Clear();
            this.cachedTagChips.Clear();
            this.trackWorld.Clear();
            this.trackTag.Clear();
            this.nextRecomputeUtc = DateTime.MinValue;
            this.nextTagScanUtc = DateTime.MinValue;
            this.handleObj = null;
            this.uiParentsObj = null;
            this.readUiOffsetMethod = null;
            this.readStdVectorMethod = null;
            this.readIntPtrMethod = null;
            this.groundDropsByName.Clear();
            this.cachedLeftSlots.Clear();
            this.cachedRightSlots.Clear();
            this.cachedRitualSlots.Clear();
            this.cachedShopSlots?.Clear();
            this.cachedLeftPanelAddress = IntPtr.Zero;
            this.cachedRightPanelAddress = IntPtr.Zero;
            this.cachedRitualGridAddress = IntPtr.Zero;
            this.cachedShopGridAddress = IntPtr.Zero;
            this.cachedLeftTotalText = string.Empty;
            this.cachedLeftTotalAnchor = Vector2.Zero;
            this.hasLeftTotalAnchor = false;
            this.nextSlotScanUtc = DateTime.MinValue;
            this.cachedExchangeLabels.Clear();
            this.nextExchangeScanUtc = DateTime.MinValue;
            this.cachedRuneshapePanelLabels.Clear();
            this.cachedRuneshapePanelAddress = IntPtr.Zero;
            this.nextRuneshapePanelScanUtc = DateTime.MinValue;
        }

        /// <inheritdoc/>
        public override void SaveSettings()
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(this.SettingPathname) ?? string.Empty);
                File.WriteAllText(this.SettingPathname, JsonConvert.SerializeObject(this.Settings, Formatting.Indented));
            }
            catch (Exception ex)
            {
                Console.WriteLine($"[LootValue] Failed to save settings: {ex.Message}");
            }
        }

        /// <inheritdoc/>
        public override void DrawSettings()
        {
            ImGui.Checkbox(this.PluginText.Label("settings.show_overlay", "Show value over ground items", "LootValueShowOverlay"), ref this.Settings.ShowOverlay);
            ImGui.Checkbox(this.PluginText.Label("settings.anchor_to_loot_tags", "Anchor to loot labels (no overlap when items pile up)", "LootValueAnchorToLootTags"), ref this.Settings.AnchorToLootTags);
            ImGui.Checkbox(this.PluginText.Label("settings.show_stash_overlay", "Show value over stash items", "LootValueShowStashOverlay"), ref this.Settings.ShowStashOverlay);
            ImGui.Checkbox(this.PluginText.Label("settings.show_stash_tab_total", "Show total value of open stash tab", "LootValueShowStashTabTotal"), ref this.Settings.ShowStashTabTotal);
            if (this.Settings.ShowStashTabTotal)
            {
                ImGui.InputFloat(this.PluginText.Label("settings.min_stash_total", "Minimum stash tab total (ex)", "LootValueMinStashTotal"), ref this.Settings.MinStashTotalEx, 1, 100, "%.2f");
                this.Settings.MinStashTotalEx = Math.Max(0, this.Settings.MinStashTotalEx);
            }

            ImGui.Checkbox(this.PluginText.Label("settings.compact_values", "Abbreviate thousands (1k)", "LootValueCompactValues"), ref this.Settings.CompactValues);
            ImGui.Checkbox(this.PluginText.Label("settings.show_inventory_overlay", "Show value over inventory items", "LootValueShowInventoryOverlay"), ref this.Settings.ShowInventoryOverlay);
            ImGui.Checkbox(this.PluginText.Label("settings.show_ritual_overlay", "Show value over Ritual rewards", "LootValueShowRitualOverlay"), ref this.Settings.ShowRitualOverlay);
            ImGui.Checkbox(this.PluginText.Label("settings.show_shop_overlay", "Show value over shop items", "LootValueShowShopOverlay"), ref this.Settings.ShowShopOverlay);
            ImGui.Checkbox(this.PluginText.Label("settings.show_currency_exchange_overlay", "Show owned-stack values in Currency Exchange", "LootValueShowCurrencyExchangeOverlay"), ref this.Settings.ShowCurrencyExchangeOverlay);
            /*
            if (ImGui.Checkbox("Show Runeshape recipes window on map enter", ref this.showRuneshapeSummary))
            {
                this.runeshapeWindowOpen = this.showRuneshapeSummary;
            }
            
            ImGui.Checkbox("Show Runeshape prices in Combinations panel", ref this.showRuneshapePanelPrices);
            */
            ImGui.Checkbox(this.PluginText.Label("settings.hide_when_game_unfocused", "Hide values when game is not focused", "LootValueHideWhenGameUnfocused"), ref this.Settings.HideWhenGameInBackground);
            ImGui.Checkbox(this.PluginText.Label("settings.hide_slot_prices_on_hover", "Hide item-panel values while hovering an item", "LootValueHideSlotPricesOnHover"), ref this.Settings.HideSlotPricesOnHover);
            ImGui.Checkbox(this.PluginText.Label("settings.reveal_unidentified_uniques", "Reveal unidentified uniques (by art)", "LootValueRevealUnidentifiedUniques"), ref this.Settings.RevealUnidentifiedUniques);
            ImGui.Checkbox(this.PluginText.Label("settings.diagnostics_window", "Diagnostics window", "LootValueDiagnosticsWindow"), ref this.Settings.DiagnosticsMode);
            ImGui.Checkbox(this.PluginText.Label("settings.slot_diagnostics", "Item-panel slot diagnostics", "LootValueSlotDiagnostics"), ref this.Settings.ShowSlotDebugInfo);

            ImGui.Separator();
            ImGui.Text(this.PluginText.T("section.display", "Display"));
            if (ImGui.RadioButton(this.PluginText.Label("currency.chaos", "Chaos", "LootValueCurrencyChaos"), this.Settings.DisplayCurrency == 2)) this.Settings.DisplayCurrency = 2;
            ImGui.SameLine();
            if (ImGui.RadioButton(this.PluginText.Label("currency.exalted", "Exalted", "LootValueCurrencyExalted"), this.Settings.DisplayCurrency == 1)) this.Settings.DisplayCurrency = 1;
            ImGui.SameLine();
            if (ImGui.RadioButton(this.PluginText.Label("currency.divine", "Divine", "LootValueCurrencyDivine"), this.Settings.DisplayCurrency == 0)) this.Settings.DisplayCurrency = 0;

            ImGui.SliderFloat(this.PluginText.Label("settings.min_value_to_show", "Min value to show (ex)", "LootValueMinValueToShow"), ref this.Settings.MinValueEx, 0f, 50f, "%.2f");
            ImGui.SliderFloat(this.PluginText.Label("settings.highlight_from", "Highlight from (ex)", "LootValueHighlightFrom"), ref this.Settings.HighlightMinEx, 0f, 200f, "%.1f");
            ImGui.SliderFloat(this.PluginText.Label("settings.font_size", "Font size", "LootValueFontSize"), ref this.Settings.FontSize, 8f, 48f, "%.0f");
            ImGui.SliderFloat(this.PluginText.Label("settings.highlight_font_size", "Highlight font size", "LootValueHighlightFontSize"), ref this.Settings.HighlightFontSize, 8f, 64f, "%.0f");
            ImGui.Checkbox(this.PluginText.Label("settings.highlight_bold", "Highlight bold", "LootValueHighlightBold"), ref this.Settings.HighlightBold);
            ImGui.SliderFloat(this.PluginText.Label("settings.vertical_offset", "Vertical offset", "LootValueVerticalOffset"), ref this.Settings.OffsetY, -50f, 50f);
            ImGui.SliderFloat(this.PluginText.Label("settings.slot_font_scale", "Stash/inventory font scale", "LootValueSlotFontScale"), ref this.Settings.SlotFontScale, 0.5f, 2f, "%.2f");
            ImGui.SliderFloat(this.PluginText.Label("settings.slot_horizontal_offset", "Stash/inventory horizontal offset", "LootValueSlotOffsetX"), ref this.Settings.SlotOffsetX, -50f, 50f);
            ImGui.SliderFloat(this.PluginText.Label("settings.slot_vertical_offset", "Stash/inventory vertical offset", "LootValueSlotOffsetY"), ref this.Settings.SlotOffsetY, -50f, 50f);
            ImGui.Checkbox(this.PluginText.Label("settings.smooth_label_motion", "Smooth label motion (velocity tracking)", "LootValueSmoothLabelMotion"), ref this.Settings.InterpolatePosition);
            if (this.Settings.InterpolatePosition)
            {
                ImGui.SliderInt(this.PluginText.Label("settings.jitter_filter", "Jitter filter (lower=stronger, no lag)", "LootValueJitterFilter"), ref this.Settings.InterpolationRate, 1, 1000);
            }

            ImGui.SliderInt(this.PluginText.Label("settings.rescan_interval", "Rescan interval (ms)", "LootValueRescanInterval"), ref this.Settings.RescanIntervalMs, 16, 1000);
            ImGui.TextDisabled(this.PluginText.T("settings.rescan_interval.tooltip", "Positions redraw every frame; rescan only re-detects items/prices."));
            ImGui.SliderInt(this.PluginText.Label("settings.slot_rescan_interval", "Stash/inventory rescan interval (ms)", "LootValueSlotRescanInterval"), ref this.Settings.SlotRescanIntervalMs, 100, 2000);
            ImGui.TextDisabled(this.PluginText.T("settings.slot_rescan_interval.tooltip", "Cached slot values draw every frame; panel traversal and pricing run at this interval."));

            ImGui.ColorEdit4(this.PluginText.Label("settings.text_color", "Text color", "LootValueTextColor"), ref this.Settings.TextColor);
            ImGui.ColorEdit4(this.PluginText.Label("settings.highlight_color", "Highlight color", "LootValueHighlightColor"), ref this.Settings.HighlightColor);

            ImGui.Separator();
            ImGui.Text(this.PluginText.T("section.price_source", "Price source"));
            if (ImGui.RadioButton("poe2scout", this.Settings.PriceSource == PoeNinjaPriceFetcher.SourcePoe2Scout))
                this.Settings.PriceSource = PoeNinjaPriceFetcher.SourcePoe2Scout;
            ImGui.SameLine();
            if (ImGui.RadioButton("poe.ninja", this.Settings.PriceSource == PoeNinjaPriceFetcher.SourcePoeNinja))
                this.Settings.PriceSource = PoeNinjaPriceFetcher.SourcePoeNinja;

            if (PoeNinjaPriceFetcher.IsUsingFallback)
            {
                ImGui.TextColored(
                    new Vector4(0.9f, 0.7f, 0.2f, 1f),
                    this.PluginText.F(
                        "status.automatic_fallback",
                        "Automatic fallback active: {0}",
                        PoeNinjaPriceFetcher.ActiveSourceName));
            }

            ImGui.InputText(this.PluginText.Label("settings.league", "League", "LootValueLeague"), ref this.Settings.League, 64);
            ImGui.SliderInt(this.PluginText.Label("settings.refresh_interval", "Refresh interval (min)", "LootValueRefreshInterval"), ref this.Settings.RefreshIntervalMin, 1, 120);
            if (ImGui.Button(this.PluginText.Label("button.refresh_prices_now", "Refresh prices now", "LootValueRefreshPricesNow")))
            {
                PoeNinjaPriceFetcher.Configure(this.Settings.PriceSource, this.Settings.League ?? string.Empty, this.Settings.RefreshIntervalMin);
                PoeNinjaPriceFetcher.ForceRefresh(this.DllDirectory, ignoreCooldown: true);
            }

            ImGui.SameLine();
            if (PoeNinjaPriceFetcher.IsFetching)
            {
                var status = PoeNinjaPriceFetcher.IsFailingOver
                    ? this.PluginText.F(
                        "status.switching_provider",
                        "Switching to {0}...",
                        PoeNinjaPriceFetcher.ActiveSourceName)
                    : this.PluginText.F(
                        "status.loading_provider",
                        "Loading from {0}...",
                        PoeNinjaPriceFetcher.ActiveSourceName);
                ImGui.TextColored(new Vector4(0.7f, 0.7f, 0.2f, 1f), status);
            }
            else if (PoeNinjaPriceFetcher.LastFetchUtc > DateTime.MinValue)
            {
                var mins = Math.Max(0, (int)(DateTime.UtcNow - PoeNinjaPriceFetcher.LastFetchUtc).TotalMinutes);
                ImGui.TextColored(new Vector4(0.5f, 0.8f, 0.5f, 1f), this.PluginText.F("status.loaded_items", "{0} items | {1} min ago", PoeNinjaPriceFetcher.LoadedItemCount, mins));
            }
        }

        /// <inheritdoc/>
        public override void DrawUI()
        {
            if (Core.States.GameCurrentState != GameStateTypes.InGameState) return;

            PoeNinjaPriceFetcher.Configure(this.Settings.PriceSource, this.Settings.League ?? string.Empty, this.Settings.RefreshIntervalMin);
            PoeNinjaPriceFetcher.RefreshIfNeeded();

            if (this.Settings.DiagnosticsMode)
            {
                this.RunDiagnostics();
                this.DrawDiagnosticsWindow();
            }

            if (this.Settings.HideWhenGameInBackground && !Core.Process.Foreground && !this.runeshapeWindowOpen)
            {
                return;
            }

            var now = DateTime.UtcNow;
            if (this.Settings.ShowOverlay && this.Settings.AnchorToLootTags)
            {
                if (this.EnsureReflection())
                {
                    if (now >= this.nextTagScanUtc)
                    {
                        this.nextTagScanUtc = now.AddMilliseconds(Math.Max(16, this.Settings.RescanIntervalMs));
                        this.ScanLootTags();
                    }

                    this.DrawTagChips();
                }
            }
            else if (this.Settings.ShowOverlay)
            {
                if (now >= this.nextRecomputeUtc)
                {
                    this.nextRecomputeUtc = now.AddMilliseconds(Math.Max(16, this.Settings.RescanIntervalMs));
                    this.RecomputeLabels();
                }

                this.DrawLabels();
            }

            if (this.Settings.ShowStashOverlay || this.Settings.ShowStashTabTotal ||
                this.Settings.ShowInventoryOverlay || this.Settings.ShowRitualOverlay || this.Settings.ShowShopOverlay ||
                this.Settings.ShowSlotDebugInfo)
            {
                this.DrawItemSlotValues();
            }

            if (this.Settings.ShowCurrencyExchangeOverlay)
            {
                this.DrawCurrencyExchangeValues();
            }

            //this.UpdateAndDrawRuneshape();

        }

        private void UpdateAndDrawRuneshape()
        {
            var areaDetails = Core.States.InGameStateObject.CurrentWorldInstance.AreaDetails;
            if (areaDetails.IsHideout || areaDetails.IsTown)
            {
                return;
            }

            var areaPtr = Core.States.InGameStateObject.CurrentAreaInstance.Address;
            var priceStamp = PoeNinjaPriceFetcher.LastFetchUtc;
            if (areaPtr != this.lastRuneshapeAreaAddress || priceStamp != this.lastRuneshapePriceStamp)
            {
                this.cachedRuneshapeRows = RuneshapeOverlay.BuildRankedRows();
                if (areaPtr != this.lastRuneshapeAreaAddress && areaPtr != IntPtr.Zero)
                {
                    this.runeshapeWindowOpen = this.showRuneshapeSummary;
                }

                this.lastRuneshapeAreaAddress = areaPtr;
                this.lastRuneshapePriceStamp = priceStamp;
            }

            if (this.showRuneshapeSummary)
            {
                var stoneNow = DateTime.UtcNow;
                if (stoneNow >= this.nextRuneshapeStoneScanUtc)
                {
                    this.nextRuneshapeStoneScanUtc = stoneNow.AddMilliseconds(500);
                    this.ScanRuneshapeStones();
                }

                RuneshapeOverlay.DrawStoneSectionsWindow(
                    this.cachedRuneshapeStones,
                    this.Settings.DisplayCurrency,
                    ref this.runeshapeWindowOpen,
                    ref this.runeshapeSearch,
                    ref this.runeshapeMinPrice);

                var gameUi = Core.States.InGameStateObject.GameUi;
                var hideWorldLabels = gameUi.IsAnyLargePanelOpen;
                if (!hideWorldLabels)
                {
                    var world = Core.States.InGameStateObject.CurrentWorldInstance;
                    RuneshapeOverlay.DrawStoneWorldLabels(
                        this.cachedRuneshapeStones,
                        pos => world.WorldToScreen(new GameOffsets.Natives.StdTuple3D<float>
                        {
                            X = pos.X,
                            Y = pos.Y,
                            Z = pos.Z,
                        }),
                        this.Settings.DisplayCurrency,
                        this.runeshapeMinPrice);
                }
            }


            if (this.showRuneshapePanelPrices && this.EnsureReflection())
            {
                var now = DateTime.UtcNow;
                if (now >= this.nextRuneshapePanelScanUtc)
                {
                    this.nextRuneshapePanelScanUtc = now.AddMilliseconds(400);
                    this.ScanRuneshapePanel();
                }

                RuneshapeOverlay.DrawPanelPrices(
                    this.cachedRuneshapePanelLabels,
                    this.cachedRuneshapeClipMin,
                    this.cachedRuneshapeClipMax,
                    this.Settings.DisplayCurrency,
                    this.runeshapeMinPrice);
            }
        }

        private void ScanRuneshapePanel()
        {
            //return;
            var now = Environment.TickCount64;
            if (now < this.nextRuneshapePanelScanTick)
            {
                return;
            }

            this.nextRuneshapePanelScanTick = now + 250;

            this.cachedRuneshapePanelLabels.Clear();
            var root = Core.States.InGameStateObject.GameUi.Address;
            if (root == IntPtr.Zero) return;
            var parents = new Dictionary<IntPtr, IntPtr>();
            var queue = new Queue<IntPtr>();
            queue.Enqueue(root);
            var titleNode = IntPtr.Zero;
            while (queue.Count > 0 && parents.Count < 8000)
            {
                var node = queue.Dequeue();
                if (!this.TryGetVisibleChildren(node, out var children)) continue;
                var text = UiElementBase.ReadLabelText(node).Split('\n')[0].Trim();
                if (RuneshapeOverlay.IsPanelTitle(text))
                {
                    titleNode = node;
                    break;
                }

                foreach (var child in children)
                {
                    if (child != IntPtr.Zero && parents.TryAdd(child, node)) queue.Enqueue(child);
                }
            }
            if (titleNode == IntPtr.Zero) return;
            var window = titleNode;
            for (var i = 0; i < 4 && parents.TryGetValue(window, out var up) && up != root; i++)
            {
                window = up;
            }

            if (PluginUiElementReflection.TryGetAbsoluteRect(window, out var wPos, out var wSize))
            {
                this.cachedRuneshapeClipMin = wPos;
                this.cachedRuneshapeClipMax = wPos + new Vector2(Math.Max(wSize.X, 900f), Math.Max(wSize.Y, 700f));
            }
            var panelQueue = new Queue<IntPtr>();
            var panelSeen = new HashSet<IntPtr>();
            panelQueue.Enqueue(window);
            while (panelQueue.Count > 0 && panelSeen.Count < 2000)
            {
                var node = panelQueue.Dequeue();
                if (node == IntPtr.Zero || !panelSeen.Add(node)) continue;
                if (!this.TryGetVisibleChildren(node, out var children)) continue;
                var text = UiElementBase.ReadLabelText(node).Split('\n')[0].Trim();
                if (node != titleNode && RuneshapeOverlay.TryParseLine(text, out var qty, out var reward))
                {
                    var unit = PoeNinjaPriceFetcher.GetPrice(reward);
                    if (unit != null && unit.PriceChaos > 0)
                    {
                        this.cachedRuneshapePanelLabels.Add(
                            new RuneshapeOverlay.PanelPriceLabel(node, unit.PriceChaos * qty));
                    }
                }

                foreach (var child in children)
                {
                    panelQueue.Enqueue(child);
                }
            }
        }

        private void ScanRuneshapeStones()
        {
            //return;
            var area = Core.States.InGameStateObject.CurrentAreaInstance;
            var areaLevel = area.CurrentAreaLevel;
            var now = Environment.TickCount64;
            var areaHash = area.AreaHash ?? string.Empty;
            if (areaHash == this.lastRuneshapeAreaHash && now < this.nextRuneshapeScanTick)
            {
                return;
            }

            this.lastRuneshapeAreaHash = areaHash;
            this.nextRuneshapeScanTick = now + 500;
            this.cachedRuneshapeStones.Clear();

            foreach (var entity in area.AwakeEntities.Values)
            {
                if (entity.Path == null ||
                    !entity.Path.Contains("Expedition2Encounter", StringComparison.OrdinalIgnoreCase))
                {
                    continue;
                }

                var sockets = 0;
                var anchorSlot = -1;
                var anchorRuneIdx = -1;
                var activatedState = 0L;


                if (entity.TryGetComponent<StateMachine>(out var sm))
                {
                    if (sm.TryGetRuneStationInfo(out var stationSockets, out var slot, out var runeIdx) &&
                        stationSockets > 0)
                    {
                        sockets = stationSockets;
                        anchorSlot = slot;
                        anchorRuneIdx = runeIdx;
                    }

                    if (sm.States != null)
                    {
                        foreach (var st in sm.States)
                        {
                            if (sockets == 0 && string.Equals(st.Name, "sockets", StringComparison.OrdinalIgnoreCase))
                            {
                                sockets = (int)st.Value;
                            }
                            else if (string.Equals(st.Name, "activated", StringComparison.OrdinalIgnoreCase))
                            {
                                activatedState = st.Value;
                            }
                        }
                    }
                }

                var worldPos = Vector3.Zero;
                if (entity.TryGetComponent<Render>(out var render))
                {
                    worldPos = new Vector3(
                        render.WorldPosition.X,
                        render.WorldPosition.Y,
                        render.WorldPosition.Z);
                }



                if (sockets <= 0)
                {
                    continue;
                }

                if (sockets <= 0 || activatedState >= 5)
                {
                    continue;
                }

                this.cachedRuneshapeStones.Add(new RuneStoneSection
                {
                    Index = this.cachedRuneshapeStones.Count + 1,
                    EntityId = entity.Id,
                    WorldPos = worldPos,
                    Sockets = sockets,
                    AnchorSlot = anchorSlot,
                    AnchorRuneIdx = anchorRuneIdx,
                    Activated = activatedState != 0,
                    Rows = RuneshapeOverlay.BuildRowsForSockets(sockets, anchorSlot, anchorRuneIdx, areaLevel),
                });
            }
        }




        /// <summary>Re-reads + reprices every ground item; throttled. The drawn position is updated live each frame.</summary>
        private void RecomputeLabels()
        {
            this.cachedLabels.Clear();

            var area = Core.States.InGameStateObject.CurrentAreaInstance;
            foreach (var entity in area.AwakeEntities.Values)
            {
                // Ground drops are identified by the WorldItem component (path-independent — the wrapper
                // entity's own path is not "Metadata/Items"; that's the inner item).
                if (!entity.TryGetComponent<WorldItem>(out var worldItem) || worldItem.ItemEntityAddress == IntPtr.Zero) continue;
                if (!entity.TryGetComponent<Render>(out var render)) continue;

                var item = ReadFreshItem(worldItem.ItemEntityAddress);
                if (item == null) continue;

                if (!this.TryPriceItem(item, out var valueEx, out var label)) continue;
                if (valueEx < this.Settings.MinValueEx) continue;

                var highlight = valueEx >= this.Settings.HighlightMinEx;
                var color = ImGui.ColorConvertFloat4ToU32(highlight ? this.Settings.HighlightColor : this.Settings.TextColor);
                this.cachedLabels.Add(new LootLabel(entity.Id, render, label, color, highlight));
            }

            // Drop tracker state for items no longer present (picked up / left the area).
            if (this.trackWorld.Count > 0)
            {
                var live = new HashSet<uint>(this.cachedLabels.Count);
                foreach (var l in this.cachedLabels) live.Add(l.EntityId);
                this.trackWorld.Keys.Where(k => !live.Contains(k)).ToList().ForEach(k => this.trackWorld.Remove(k));
            }
        }

        private void DrawLabels()
        {
            if (this.cachedLabels.Count == 0) return;

            var fg = ImGui.GetBackgroundDrawList();
            var font = ImGui.GetFont();
            var baseSize = ImGui.GetFontSize();
            var world = Core.States.InGameStateObject.CurrentWorldInstance;

            foreach (var label in this.cachedLabels)
            {
                // Anchor to the GROUND (stable TerrainHeight), not WorldPosition.Z — that Z is the item's
                // animated/bobbing model height, which makes the projected point oscillate. TerrainHeight is
                // constant for a stationary drop, so the only moving input becomes the camera (smoothed below).
                var screen = world.WorldToScreen(label.Render.WorldPosition, label.Render.TerrainHeight);
                if (screen == Vector2.Zero) continue;

                // Velocity-tracking filter: GH samples the camera at 120Hz from a 90Hz source, so the raw
                // projected point of a STATIC item beats ~1-2px along the path. Tracking screen velocity and
                // advancing by it each frame removes that without the lag a plain low-pass would add.
                if (this.Settings.InterpolatePosition)
                {
                    screen = Track(this.trackWorld, label.EntityId, screen, this.Settings.InterpolationRate);
                }

                var fontSize = label.Highlight ? this.Settings.HighlightFontSize : this.Settings.FontSize;
                var textWidth = ImGui.CalcTextSize(label.Text).X * (fontSize / baseSize);
                var pos = new Vector2(screen.X - (textWidth / 2f), screen.Y + this.Settings.OffsetY);
                this.DrawValueLabel(fg, font, baseSize, pos, label.Text, label.Color, label.Highlight);
            }
        }

        /// <summary>Draws one value label (background chip + shadowed text, faux-bold when highlighted)
        /// at the given top-left screen position. Shared by world-space and loot-tag modes.</summary>
        private void DrawValueLabel(ImDrawListPtr fg, ImFontPtr font, float baseSize, Vector2 pos, string text, uint color, bool highlight)
        {
            const uint shadow = 0xCC000000u;
            var fontSize = highlight ? this.Settings.HighlightFontSize : this.Settings.FontSize;
            var bold = highlight && this.Settings.HighlightBold;
            var textWidth = ImGui.CalcTextSize(text).X * (fontSize / baseSize);

            fg.AddRectFilled(pos - new Vector2(3f, 1f), pos + new Vector2(textWidth + 3f, fontSize + 1f), 0xB0000000u, 3f);
            fg.AddText(font, fontSize, pos + new Vector2(1f, 1f), shadow, text);
            fg.AddText(font, fontSize, pos, color, text);
            if (bold)
            {
                // Faux-bold: redraw offset by 1px so the glyphs thicken.
                fg.AddText(font, fontSize, pos + new Vector2(1f, 0f), color, text);
            }
        }

        // ---- Loot-tag mode: anchor value chips to the game's loot labels (found via a UI-tree scan) ----

        private bool EnsureReflection()
        {
            if (this.handleObj != null) return true;
            var handleProp = typeof(GameProcess).GetProperty("Handle", BindingFlags.Instance | BindingFlags.NonPublic);
            this.handleObj = handleProp?.GetValue(Core.Process);
            if (this.handleObj == null) return false;

            var methods = this.handleObj.GetType().GetMethods(BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
            var readMem = methods.First(m => m.Name == "ReadMemory" && m.IsGenericMethod && m.GetParameters().Length == 1);
            var readVec = methods.First(m => m.Name == "ReadStdVector" && m.IsGenericMethod);
            this.readUiOffsetMethod = readMem.MakeGenericMethod(typeof(UiElementBaseOffset));
            this.readStdVectorMethod = readVec.MakeGenericMethod(typeof(IntPtr));
            this.readIntPtrMethod = readMem.MakeGenericMethod(typeof(IntPtr));
            return true;
        }

        /// <summary>BFS the visible UI tree; ground loot label elements are matched 1-to-1 to live
        /// WorldItem entities (by name, stack count, and screen proximity) so unidentified uniques
        /// and shared-base drops price accurately while staying anchored to the game's loot labels.</summary>
        private void ScanLootTags()
        {
            this.cachedTagChips.Clear();
            var drops = this.CollectGroundDrops();
            if (drops.Count == 0 || this.groundDropsByName.Count == 0)
            {
                this.trackTag.Clear();
                return;
            }

            var gameUi = Core.States.InGameStateObject.GameUi;
            var root = gameUi.Address;
            var leftPanel = gameUi.LeftPanel.Address;
            var rightPanel = gameUi.RightPanel.Address;
            var chatParent = gameUi.ChatParent.Address;
            if (root == IntPtr.Zero || this.readUiOffsetMethod == null || this.readStdVectorMethod == null) return;

            var candidates = new List<TagCandidate>();
            var queue = new Queue<IntPtr>();
            var visited = new HashSet<IntPtr>();
            queue.Enqueue(root);
            while (queue.Count > 0 && visited.Count < 20000)
            {
                var el = queue.Dequeue();
                if (el == IntPtr.Zero || !visited.Add(el)) continue;
                // Stash, inventory, vendor, chat, and other panel subtrees cannot contain ground loot labels.
                if (el != root && (el == leftPanel || el == rightPanel || el == chatParent)) continue;
                if (this.readUiOffsetMethod.Invoke(this.handleObj, new object[] { el }) is not UiElementBaseOffset off) continue;
                if (el != root && !UiElementBaseFuncs.IsVisibleChecker(off.Flags)) continue;

                if (this.readStdVectorMethod.Invoke(this.handleObj, new object[] { off.ChildrensPtr }) is IntPtr[] kids)
                {
                    foreach (var k in kids) queue.Enqueue(k);
                }

                var text = UiElementBase.ReadLabelText(el);
                if (text.Length < 3) continue;
                var newline = text.IndexOf('\n');
                var firstLine = (newline < 0 ? text : text[..newline]).Trim();
                if (firstLine.Length < 3) continue;

