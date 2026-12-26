namespace Runeseeker
{
    using GameHelper;
    using GameHelper.Plugin;
    using GameHelper.RemoteObjects.Components;
    using GameHelper.RemoteObjects.States.InGameStateObjects;
    using ImGuiNET;
    using Newtonsoft.Json;
    using System;
    using System.Collections.Generic;
    using System.IO;
    using System.Numerics;
    using System.Runtime.InteropServices;
    using System.Security.Cryptography;

    public sealed class Runeseeker : PCore<RuneseekerSettings>
    {
        private const string DetonatorPath = "Metadata/MiscellaneousObjects/Expedition/ExpeditionDetonator";
        private const string ExplosivePath = "Metadata/MiscellaneousObjects/Expedition/ExpeditionExplosive";
        private const string PolePath = "Metadata/MiscellaneousObjects/Expedition/ExpeditionConnectorPole";
        private const string RemnantPath = "Metadata/MiscellaneousObjects/Expedition2/Expedition2Encounter";

        private readonly RecipeCatalog catalog = new();
        private readonly ChainPlanner planner = new();
        private readonly IRemnantSocketReader socketReader = new StateMachineRemnantSocketReader();
        private readonly List<ExpeditionNode> nodes = new(64);
        private readonly List<(uint Id, Vector2 Pos)> placed = new(16);
        private IPriceProvider? prices;
        private string lastAreaHash = string.Empty;
        private Vector2 detonatorPos;
        private Vector2 lastSleepScanPos;
        private bool hasDetonator;
        private readonly List<Vector2> placedCoords = new(16);
        private readonly Dictionary<uint, Vector2> knownPlaced = new();
        private IntPtr chargesLabelAddr;
        private long nextChargesScanTick;
        private int initialMaxCharges;
        private Vector2 cachedDetonatorPos;
        private readonly Dictionary<uint, Vector2> seenDetonatorsById = new();
        private bool forceRebuild;
        private bool summaryReadable = true;
        private string SettingPathname => Path.Join(this.DllDirectory, "config", "settings.txt");

        public override void OnEnable(bool isGameOpened)
        {
            if (File.Exists(this.SettingPathname))
                this.Settings = JsonConvert.DeserializeObject<RuneseekerSettings>(
    File.ReadAllText(this.SettingPathname),
    new JsonSerializerSettings { ObjectCreationHandling = ObjectCreationHandling.Replace })
    ?? new RuneseekerSettings();
            this.prices = new LootValuePriceProvider(this.DllDirectory);
            this.catalog.Load(this.DllDirectory, this.Settings.RuneWeightsByName);
            this.ResetAreaCache();
        }

        public override void OnDisable()
        {
            this.ResetAreaCache();
            this.prices?.ClearCache();
        }

        public override void SaveSettings()
        {
            Directory.CreateDirectory(Path.GetDirectoryName(this.SettingPathname) ?? string.Empty);
            File.WriteAllText(this.SettingPathname, JsonConvert.SerializeObject(this.Settings, Formatting.Indented));
            this.catalog.RebuildWeightTable(this.Settings.RuneWeightsByName);
            this.forceRebuild = true;
            this.lastSleepScanPos = new Vector2(float.MinValue, float.MinValue);
        }

        private void ResetAreaCache()
        {
            this.planner.Clear();
            this.nodes.Clear();
            this.placed.Clear();
            this.placedCoords.Clear();
            this.knownPlaced.Clear();
            this.seenDetonatorsById.Clear();
            this.cachedDetonatorPos = Vector2.Zero;
            this.chargesLabelAddr = IntPtr.Zero;
            this.nextChargesScanTick = 0;
            this.initialMaxCharges = 0;
            this.hasDetonator = false;
            this.forceRebuild = true;
            this.lastSleepScanPos = new Vector2(float.MinValue, float.MinValue);
        }
        private void IngestEntity(uint id, Entity e, int areaLevel)
        {
            if (id >= 0x40000000 || e.Path == PolePath) return;
            if (!e.TryGetComponent<Render>(out var render)) return;
            var pos = new Vector2(render.GridPosition.X, render.GridPosition.Y);
            if (e.Path == DetonatorPath) { this.seenDetonatorsById[id] = pos; this.detonatorPos = pos; this.hasDetonator = true; return; }
            if (e.Path == ExplosivePath) { this.placed.Add((id, pos)); return; }
            if (e.Path != RemnantPath || !this.socketReader.TryRead(e, out var st) || st.ActivatedState is 0 or >= 5) return;
            float bestVal = 0f, carry = 0f;
            ulong carryMask = 0;
            foreach (var r in this.catalog.Recipes)
            {
                if (!RecipeCatalog.Matches(r, areaLevel, st.Sockets, st.AnchorRuneIdx, st.AnchorSlot)) continue;
                if (st.LockedRuneNames is { Length: > 0 })
                {
                    if (r.RuneIndices.Length != st.LockedRuneNames.Length) continue;
                    bool sameRunes = true;
                    for (int s = 0; s < r.RuneIndices.Length; s++)
                    {
                        string catName = (uint)r.RuneIndices[s] < (uint)this.catalog.RuneNames.Count
                            ? this.catalog.RuneNames[r.RuneIndices[s]]
                            : string.Empty;
                        string memName = st.LockedRuneNames[s];
                        if (memName.Length == 0 ||
                            (!memName.Contains(catName, StringComparison.OrdinalIgnoreCase) &&
                             !catName.Contains(memName, StringComparison.OrdinalIgnoreCase)))
                        {
                            sameRunes = false;
                            break;
                        }
                    }
                    if (!sameRunes) continue;
                }

                float sumW = 0f;
                ulong slotBits = 0;
                for (int idx = 0; idx < r.RuneIndices.Length; idx++)
                    if ((st.CarrySlotsMask & (1 << idx)) != 0 && (uint)r.RuneIndices[idx] < (uint)this.catalog.RuneWeightsByIndex.Length)
                    { sumW += this.catalog.RuneWeightsByIndex[r.RuneIndices[idx]]; slotBits |= 1UL << r.RuneIndices[idx]; }
                if (sumW > carry) { carry = sumW; carryMask = slotBits; }
                if (this.prices != null && this.prices.TryGetChaosPrice(r.RewardName, out var chaos) && chaos >= this.GetMinThresholdChaos())
                    bestVal = MathF.Max(bestVal, (float)chaos);
            }
            this.nodes.Add(new ExpeditionNode(
                id, pos, bestVal, carry,
                this.Settings.ConsiderRerolls && !st.IsRerolled,
                false, st.Sockets, st.AnchorRuneIdx, st.AnchorSlot, st.LockedRuneNames,
                this.ScoreReward(bestVal), carryMask));
       }

        private double GetCurrencyUnitChaos()
        {
            if (this.prices == null) return 1.0;
            return this.Settings.DisplayCurrency switch
            {
                0 => this.prices.TryGetChaosPrice("Divine Orb", out var d) ? d : 100.0,
                2 => this.prices.TryGetChaosPrice("Exalted Orb", out var e) ? e : 1.0,
                _ => 1.0,
            };
        }

        private float ScoreReward(float chaos)
        {
            if (this.Settings.PlannerMode != 2) return chaos;
            double unit = this.GetCurrencyUnitChaos();
            float w = 0f;
            foreach (var tier in this.Settings.RewardTiers)
                if (chaos >= tier.MinChaos * unit && tier.Weight > w) w = tier.Weight;
            return w;
        }

        private int lastNodesSig;

        private int ComputeNodesSignature()
        {
            var hc = new HashCode();
            foreach (var n in this.nodes)
            {
                hc.Add(n.EntityId);
                hc.Add(n.Sockets);
                hc.Add(n.AnchorSlot);
                hc.Add(n.AnchorRuneIdx);
                hc.Add(n.CanReroll);
                hc.Add(n.ValueScore);
            }
            hc.Add(this.placedCoords.Count);
            foreach (var p in this.placedCoords)
            {
                hc.Add((int)MathF.Round(p.X));
                hc.Add((int)MathF.Round(p.Y));
            }
            hc.Add(this.Settings.PlannerMode);
            hc.Add(this.initialMaxCharges);
            hc.Add(this.Settings.ConsiderRerolls);
            hc.Add(this.Settings.Mode2Strategy);
            hc.Add(this.Settings.IncludeRewardTiers);
            hc.Add(this.Settings.FullRebuildNoPenalty);
            hc.Add(this.Settings.IgnoreWavesInUniqueMode);
            hc.Add(this.Settings.RerollExpectedValue);
            return hc.ToHashCode();
        }

        private int ReadRemainingCharges(int fallbackMax)
        {
            if (this.chargesLabelAddr != IntPtr.Zero)
            {
                string cached = GameHelper.RemoteObjects.UiElement.UiElementBase.ReadLabelText(this.chargesLabelAddr).Split('\n')[0].Trim();
                if (int.TryParse(cached, out int rem) && rem >= 0 && rem <= 99)
                    return rem;
                this.chargesLabelAddr = IntPtr.Zero;
            }

            long now = Environment.TickCount64;
            if (now < this.nextChargesScanTick) return -1;
            this.nextChargesScanTick = now + 500;

            var flags = System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
            var h = Core.Process.GetType().GetProperty("Handle", flags)?.GetValue(Core.Process);
            var rmOff = h?.GetType().GetMethod("ReadMemory", flags, new[] { typeof(IntPtr) })
                ?.MakeGenericMethod(typeof(GameOffsets.Objects.UiElement.UiElementBaseOffset));
            var rvPtr = h?.GetType().GetMethod("ReadStdVector", flags, new[] { typeof(GameOffsets.Natives.StdVector) })
                ?.MakeGenericMethod(typeof(IntPtr));
            var uiParents = GameHelper.Plugin.PluginUiElementReflection.CreateParents();
            var root = Core.States.InGameStateObject.GameUi.Address;
            if (h == null || rmOff == null || rvPtr == null || uiParents == null || root == IntPtr.Zero)
                return -1;

            var disp = ImGui.GetIO().DisplaySize;
            var visited = new HashSet<IntPtr>();
            var q = new Queue<IntPtr>();
            q.Enqueue(root);
            var foundHud = new List<(float X, IntPtr Addr, int Val)>();
            while (q.Count > 0 && visited.Count < 8000)
            {
                var cur = q.Dequeue();
                if (cur == IntPtr.Zero || !visited.Add(cur)) continue;
                if (rmOff.Invoke(h, new object[] { cur }) is not GameOffsets.Objects.UiElement.UiElementBaseOffset off) continue;
                if (cur != root && !GameOffsets.Objects.UiElement.UiElementBaseFuncs.IsVisibleChecker(off.Flags)) continue;

                string txt = GameHelper.RemoteObjects.UiElement.UiElementBase.ReadLabelText(cur).Split('\n')[0].Trim();
                if (int.TryParse(txt, out int val) && val >= 0 && val <= Math.Max(fallbackMax, 40))
                {
                    var el = GameHelper.Plugin.PluginUiElementReflection.CreateUiElement(cur, uiParents);
                    if (el != null)
                    {
                        var pos = (Vector2)GameHelper.Plugin.PluginUiElementReflection.UiElementPositionProperty!.GetValue(el)!;
                        if (pos.X >= disp.X * 0.45f && pos.Y >= disp.Y * 0.78f)
                        {
                            foundHud.Add((pos.X, cur, val));
                        }
                    }
                }

                var kids = rvPtr.Invoke(h, new object[] { off.ChildrensPtr }) as IntPtr[] ?? [];
                foreach (var c in kids)
                    if (c != IntPtr.Zero) q.Enqueue(c);
            }
            if (foundHud.Count == 0) return -1;
            foundHud.Sort(static (a, b) => a.X.CompareTo(b.X));
            var orderedIds = new List<uint>(this.seenDetonatorsById.Keys);
            orderedIds.Sort();
            int detIdx = orderedIds.FindIndex(k =>
                Vector2.DistanceSquared(this.seenDetonatorsById[k], this.detonatorPos) <= 10000f);
            var pick = foundHud[Math.Clamp(detIdx < 0 ? 0 : detIdx, 0, foundHud.Count - 1)];
            this.chargesLabelAddr = pick.Addr;
            return pick.Val;

        }


        private void RefreshAreaState(Vector2 playerGrid, bool isLogbook, int areaLevel, byte[] grid, int bpr, int maxK, float rangeL, float radiusR, bool dupRunic)
        {
            var area = Core.States.InGameStateObject.CurrentAreaInstance;
            if (!string.Equals(area.AreaHash, this.lastAreaHash, StringComparison.Ordinal))
            {
                this.lastAreaHash = area.AreaHash;
                this.ResetAreaCache();
            }

            bool scanSleep = (isLogbook || this.hasDetonator) && Vector2.DistanceSquared(playerGrid, this.lastSleepScanPos) >= 2025f;
            if (scanSleep)
                this.lastSleepScanPos = playerGrid;

            this.nodes.Clear();
            this.placed.Clear();
            foreach (var (key, entity) in area.AwakeEntities)
                this.IngestEntity(key.id, entity, areaLevel);
            foreach (var (key, entity) in area.SleepingEntities)
            {
                if (0x40000000u > key.id)
                    this.IngestEntity(key.id, entity, areaLevel);
            }

            this.nodes.Sort(static (a, b) => a.EntityId.CompareTo(b.EntityId));
            foreach (var item in this.placed)
                this.knownPlaced[item.Id] = item.Pos;

            int remCharges = this.ReadRemainingCharges(maxK);
            int placedNow = -1;
            if (this.hasDetonator && Vector2.DistanceSquared(this.detonatorPos, this.cachedDetonatorPos) > 10000f)
            {
                this.cachedDetonatorPos = this.detonatorPos;
                this.chargesLabelAddr = IntPtr.Zero;
                this.nextChargesScanTick = 0;
                this.initialMaxCharges = 0;
                this.knownPlaced.Clear();
            }

            if (remCharges >= 0)
            {
                if (remCharges > this.initialMaxCharges)
                    this.initialMaxCharges = remCharges;
                placedNow = Math.Max(0, this.initialMaxCharges - remCharges);
            }


            int effectiveMaxK = this.initialMaxCharges > 0 ? this.initialMaxCharges : maxK;

            var sortedIds = new List<uint>(this.knownPlaced.Keys);
            sortedIds.Sort();
            if (placedNow >= 0)
            {
                while (sortedIds.Count > placedNow)
                {
                    uint lastId = sortedIds[^1];
                    sortedIds.RemoveAt(sortedIds.Count - 1);
                    this.knownPlaced.Remove(lastId);
                }
            }

            this.placedCoords.Clear();
            foreach (var pid in sortedIds)
                this.placedCoords.Add(this.knownPlaced[pid]);
            int sig = this.ComputeNodesSignature();
            bool sigChanged = sig != this.lastNodesSig;
            if ((isLogbook || this.hasDetonator) && !this.Settings.PauseAutoRebuild && (this.forceRebuild || sigChanged))
            {
                this.lastNodesSig = sig;
                this.forceRebuild = false;
                this.planner.Solve(
                    this.detonatorPos, this.nodes, this.placedCoords,
                    effectiveMaxK, rangeL, radiusR * 0.95f, grid, bpr,
                    this.Settings, dupRunic, this.catalog.RuneWeightsByIndex);
            }
        }

        [DllImport("user32.dll")]
        private static extern IntPtr GetForegroundWindow();

        [DllImport("user32.dll")]
        private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

        private static bool IsSelfForeground()
        {
            var hwnd = GetForegroundWindow();
            if (hwnd == IntPtr.Zero) return false;
            GetWindowThreadProcessId(hwnd, out uint pid);
            return pid == (uint)Environment.ProcessId;
        }

        public override void DrawUI()
        {
            var ui = Core.States.InGameStateObject.GameUi;
            var largeMap = ui.LargeMap;
            bool uiFocused = IsSelfForeground();
            if ((!Core.Process.Foreground && !uiFocused) ||
                                Core.States.GameCurrentState != GameHelper.RemoteEnums.GameStateTypes.InGameState)
            {
                return;
            }

            var world = Core.States.InGameStateObject.CurrentWorldInstance;
            var area = Core.States.InGameStateObject.CurrentAreaInstance;
            bool isLogbook = world.AreaDetails.Id.StartsWith("ExpeditionLogBook_", StringComparison.Ordinal);
            var player = area.Player;
            if (!player.TryGetComponent<Render>(out var pRender)) return;
            var pGrid = new Vector2(pRender.GridPosition.X, pRender.GridPosition.Y); this.ComputeAreaParams(area, out int maxK, out float rangeL, out float radiusR, out bool dupRunic);
            this.RefreshAreaState(
                pGrid,
                isLogbook,
                area.CurrentAreaLevel,
                area.GridWalkableData,
                area.TerrainMetadata.BytesPerRow,
                maxK,
                rangeL,
                radiusR,
                dupRunic);
            ImGui.Begin("RuneseekerOverlay", ImGuiWindowFlags.AlwaysAutoResize | ImGuiWindowFlags.NoTitleBar);
            ulong pathRunes = 0;
            for (int i = 0; i < this.planner.ActivePath.Count; i++)
                foreach (var n in this.nodes)
                    if (Vector2.DistanceSquared(this.planner.ActivePath[i], n.GridPos) <= radiusR * radiusR)
                        pathRunes |= n.CarryRunesMask;
            int uniqueRunes = System.Numerics.BitOperations.PopCount(pathRunes);
            ImGui.Text($"Mode {this.Settings.PlannerMode} | {this.placedCoords.Count}/{(this.initialMaxCharges > 0 ? this.initialMaxCharges : maxK)} | Path {this.planner.ActivePath.Count} | Runes {uniqueRunes} | Score {this.planner.LastNetScore:F1} | Div {this.planner.LastDiverge}");
            ImGui.SameLine();
            if (ImGui.SmallButton("Rebuild")) this.forceRebuild = true;
            ImGui.SameLine();
            ImGui.Checkbox("Pause", ref this.Settings.PauseAutoRebuild);
            ImGui.End();
            this.DrawRuneshapePanelOverlay(area.CurrentAreaLevel);
            bool showMapOverlay = largeMap.IsVisible && !ui.IsAnyLargePanelOpen && this.panelRows.Count == 0;
            if (showMapOverlay)
            {
                this.DrawMapMarkers(largeMap, pGrid, radiusR, rangeL);
                this.DrawRecipesWindow(area.CurrentAreaLevel);
            }

            if (this.Settings.ShowSummaryWindow)
                this.DrawSummaryWindow(radiusR);

        }

        private void DrawSummaryWindow(float radiusR)
        {
            if (!ImGui.Begin("Runeseeker Summary", ref this.Settings.ShowSummaryWindow))
            {
                ImGui.End();
                return;
            }
            ImGui.Checkbox("Readable mode", ref this.summaryReadable);

            if (ImGui.CollapsingHeader("Active rules"))
            {
                ImGui.Text($"Mode={this.Settings.PlannerMode} | Strat={this.Settings.Mode2Strategy} | Tiers={this.Settings.IncludeRewardTiers} | FullRebuild={this.Settings.FullRebuildNoPenalty}");
                ImGui.Text($"IgnoreWaves={this.Settings.IgnoreWavesInUniqueMode} | Rerolls={this.Settings.ConsiderRerolls} | Thr={this.Settings.RerollExpectedValue:F2} | MinFinal={this.Settings.MinFinalSockets}");
            }
            if (ImGui.CollapsingHeader($"Remnants ({this.nodes.Count})"))
            {
                foreach (var n in this.nodes)
                {
                    int waves = Math.Max(1, n.Sockets - 1);
                    if (ImGui.TreeNode($"#{n.EntityId} | S={n.Sockets} (W={waves}) | CarryW={n.CarryRuneWeight:F1} | Plan={n.PlanScore:F1} | {(n.LockedRuneNames != null ? "locked" : "raw")}##sum_{n.EntityId}"))
                    {
                        string rerollTag = !this.Settings.ConsiderRerolls || !n.CanReroll
                            ? "no"
                            : (n.CarryRuneWeight < this.Settings.RerollExpectedValue ? "yes (weight < thr)" : (this.Settings.MinFinalSockets > 0 && n.Sockets < this.Settings.MinFinalSockets ? "only if final (low sockets)" : "no (above thr)"));
                        ImGui.Text(this.summaryReadable
                            ? $"Price: {this.FormatRoundedPrice(n.ValueScore)} | Reroll: {rerollTag}"
                            : $"Price={this.FormatRoundedPrice(n.ValueScore)} | CanReroll={n.CanReroll} | Mask=0x{n.CarryRunesMask:X}");
                        for (int b = 0; b < 64 && b < this.catalog.RuneWeightsByIndex.Length; b++)
                            if ((n.CarryRunesMask & (1UL << b)) != 0)
                            {
                                string rName = this.catalog.RuneNames.TryGetValue(b, out var rn) ? rn : $"rune#{b}";
                                ImGui.Text(this.summaryReadable
                                    ? $"  {rName}: weight {this.catalog.RuneWeightsByIndex[b]:F2}"
                                    : $"  rune#{b} ({rName}): w={this.catalog.RuneWeightsByIndex[b]:F2}");
                            }
                        ImGui.TreePop();
                }
            }
            }
            if (ImGui.CollapsingHeader($"Chain steps ({this.planner.ActivePath.Count})"))
            {
                ulong seen = 0;
                float rSq = radiusR * radiusR;
                for (int i = 0; i < this.planner.ActivePath.Count; i++)
                {
                    var hitIds = new List<uint>();
                    ulong stepNew = 0;
                    ulong stepDup = 0;
                    foreach (var n in this.nodes)
                    {
                        if (Vector2.DistanceSquared(this.planner.ActivePath[i], n.GridPos) > rSq) continue;
                        hitIds.Add(n.EntityId);
                        stepNew |= n.CarryRunesMask & ~seen;
                        stepDup |= n.CarryRunesMask & seen;
                    }
                    seen |= stepNew;
                    string ids = hitIds.Count > 0 ? string.Join(",", hitIds.ConvertAll(id => $"#{id}")) : "empty";
                    int newCnt = System.Numerics.BitOperations.PopCount(stepNew);
                    int dupCnt = System.Numerics.BitOperations.PopCount(stepDup);
                    if (ImGui.TreeNode($"Step {i + 1}: {ids} | +{newCnt} new | {dupCnt} dup##step_{i}"))
                    {
                        ImGui.Text($"NewMask=0x{stepNew:X} | DupMask=0x{stepDup:X} | TotalUnique={System.Numerics.BitOperations.PopCount(seen)}");
                        ImGui.TreePop();
                    }
                }
            }
            ImGui.End();
        }


        private void DrawMapMarkers(dynamic largeMap, Vector2 pGrid, float radiusR, float rangeL)
        {
            var dl = ImGui.GetBackgroundDrawList();
            var area = Core.States.InGameStateObject.CurrentAreaInstance;
            float pHeight = area.Player.TryGetComponent<Render>(out var pr) ? pr.TerrainHeight : 0f;
            var heights = area.GridHeightData;
            var baseRes = GameOffsets.Objects.UiElement.UiElementBaseFuncs.BaseResolution;
            float baseDiag = (float)Math.Sqrt((baseRes.X * baseRes.X) + (baseRes.Y * baseRes.Y));

            Vector2 ToScreen(Vector2 g)
            {
                int ix = (int)g.X, iy = (int)g.Y;
                float h = heights.Length > 0 && (uint)iy < (uint)heights.Length && (uint)ix < (uint)heights[iy].Length
                    ? heights[iy][ix] : pHeight;
                return LargeMapProjector.GridToScreen(
                    g, pGrid, h - pHeight, largeMap.Center, largeMap.Shift, largeMap.DefaultShift,
                    largeMap.Size.Y, baseDiag, (float)baseRes.Y, largeMap.Zoom, this.Settings);
            }
            float rSq = radiusR * radiusR;
            foreach (var node in this.nodes)
            {
                bool covered = false;
                foreach (var p in this.placedCoords)
                    if (Vector2.DistanceSquared(p, node.GridPos) <= rSq) { covered = true; break; }
                dl.AddCircleFilled(ToScreen(node.GridPos), 5f, covered ? 0xFF00E676u : 0xFFFFB300u);
                if (this.Settings.ShowRemnantOutsideLabels && node.ValueScore > 0f && this.prices != null)
                {
                    var sp = ToScreen(node.GridPos);
                    dl.AddText(new Vector2(sp.X + 8f, sp.Y - 7f), 0xFFFFFFFFu, this.FormatRoundedPrice(node.ValueScore));
                }
            }
            if (!this.hasDetonator || this.planner.ActivePath.Count == 0) return;
            int nextIdx = this.placedCoords.Count;
            var prev = nextIdx > 0 && nextIdx <= this.planner.ActivePath.Count
                ? ToScreen(this.planner.ActivePath[nextIdx - 1])
                : ToScreen(this.detonatorPos);
            for (int i = nextIdx; i < this.planner.ActivePath.Count; i++)
            {
                var pt = this.planner.ActivePath[i];
                var cur = ToScreen(pt);
                var edge = ToScreen(pt + new Vector2(radiusR, 0f));
                bool isNext = i == nextIdx;
                uint col = isNext ? 0xFF00FF7Fu : 0x60FFE500u;
                dl.AddLine(prev, cur, col, isNext ? 3.5f : 1.5f);
                dl.AddCircle(cur, Vector2.Distance(cur, edge), col, 48, isNext ? 3f : 1.5f);
                dl.AddCircleFilled(cur, isNext ? 7f : 4f, col);
                dl.AddText(new Vector2(cur.X + 9f, cur.Y - 9f), isNext ? 0xFF00FF7Fu : 0xCCFFFFFFu, $"{i + 1}");
                prev = cur;
            }

            if (this.Settings.PlannerMode == 2 && this.Settings.ConsiderRerolls)
            {
                int lastStep = this.planner.ActivePath.Count - 1;
                ulong seen = 0;
                var midFresh = new Dictionary<uint, float>();
                var midSet = new HashSet<uint>();
                var lastSet = new HashSet<uint>();
                for (int i = 0; i <= lastStep; i++)
                {
                    foreach (var n in this.nodes)
                    {
                        if (Vector2.DistanceSquared(this.planner.ActivePath[i], n.GridPos) > rSq) continue;
                        if (i == lastStep) { lastSet.Add(n.EntityId); continue; }
                        if (!midSet.Add(n.EntityId)) continue;
                        ulong nb = n.CarryRunesMask & ~seen;
                        seen |= nb;
                        float fw = 0f;
                        for (int b = 0; nb != 0 && b < 64; b++)
                            if ((nb & (1UL << b)) != 0 && b < this.catalog.RuneWeightsByIndex.Length)
                                fw += this.catalog.RuneWeightsByIndex[b];
                        midFresh[n.EntityId] = fw;
                    }
                }
                foreach (var n in this.nodes)
                {
                    if (!n.CanReroll) continue;
                    var sp = ToScreen(n.GridPos);
                    if (midSet.Contains(n.EntityId) && midFresh[n.EntityId] < this.Settings.RerollExpectedValue)
                        dl.AddText(new Vector2(sp.X + 8f, sp.Y - 22f), 0xFF00D7FFu, "[REROLL]");
                    else if (!midSet.Contains(n.EntityId) && lastSet.Contains(n.EntityId) && this.Settings.MinFinalSockets > 0 && n.Sockets < this.Settings.MinFinalSockets)
                        dl.AddText(new Vector2(sp.X + 8f, sp.Y - 22f), 0xFF00D7FFu, "[REROLL]");
                    else if (!midSet.Contains(n.EntityId) && !lastSet.Contains(n.EntityId))
                    {
                        ulong nb = n.CarryRunesMask & ~seen;
                        float fw = 0f;
                        float lSq = rangeL * rangeL;
                        bool reachable = Vector2.DistanceSquared(this.detonatorPos, n.GridPos) <= lSq;
                        for (int i = 0; !reachable && i < this.planner.ActivePath.Count; i++)
                            if (Vector2.DistanceSquared(this.planner.ActivePath[i], n.GridPos) <= lSq)
                                reachable = true;
                        if (reachable && fw < this.Settings.RerollExpectedValue)
                            dl.AddText(new Vector2(sp.X + 8f, sp.Y - 22f), 0xAA88D7FFu, "[REROLL?]");

                    }
                }
            }

            if (this.Settings.ShowIdsOnRemnants || this.Settings.ShowMarkersOnMinimap)
            {
                var world = Core.States.InGameStateObject.CurrentWorldInstance;
                var remArea = Core.States.InGameStateObject.CurrentAreaInstance;
                foreach (var n in this.nodes)
                {
                    if (this.Settings.ShowMarkersOnMinimap)
                    {
                        var sp = ToScreen(n.GridPos);
                        dl.AddText(new Vector2(sp.X + 8f, sp.Y + 6f), 0xFFFFFFFFu, $"#{n.EntityId}");
                    }
                    if (this.Settings.ShowIdsOnRemnants)
                    {
                        foreach (var (k, ent) in remArea.AwakeEntities)
                        {
                            if (k.id != n.EntityId || !ent.TryGetComponent<Render>(out var ren)) continue;
                            var wp = world.WorldToScreen(ren.WorldPosition);
                            dl.AddText(new Vector2(wp.X - 16f, wp.Y + 8f), 0xFFFFFFFFu, $"#{n.EntityId}");
                            if (n.ValueScore > 0f)
                                dl.AddText(new Vector2(wp.X - 16f, wp.Y - 12f), 0xFF00D7FFu, this.FormatRoundedPrice(n.ValueScore));
                            break;
                        }
                    }
                }

            }
        }

        private static readonly string[] CurrencyLabels = { "Divine", "Chaos", "Exalt" };

        private double GetMinThresholdChaos()
        {
            if (this.prices == null) return this.Settings.MinRewardPriceChaos;
            double unit = this.Settings.DisplayCurrency switch
            {
                0 => this.prices.TryGetChaosPrice("Divine Orb", out var d) ? d : 100.0,
                2 => this.prices.TryGetChaosPrice("Exalted Orb", out var e) ? e : 1.0,
                _ => 1.0,
            };
            return this.Settings.MinRewardPriceChaos * unit;
        }

        private string FormatRoundedPrice(double priceChaos)
        {
            double divRate = this.prices != null && this.prices.TryGetChaosPrice("Divine Orb", out var d) ? d : 100.0;
            double exRate = this.prices != null && this.prices.TryGetChaosPrice("Exalted Orb", out var e) ? e : 1.0;
            return this.Settings.DisplayCurrency switch
            {
                0 => $"{Math.Floor((priceChaos / divRate) * 100.0) / 100.0:F2} divine",
                1 => $"{Math.Floor(priceChaos * 10.0) / 10.0:F1} chaos",
                _ => $"{Math.Floor(priceChaos / exRate):F0} exalt",
            };
        }

        private long nextPanelScanTick;
        private IntPtr panelWinAddr;
        private readonly List<(IntPtr Addr, double Chaos, bool IsBestRune)> panelRows = new();

        private void DrawRuneshapePanelOverlay(int areaLevel)
        {
            if (this.prices == null) return;
            long now = Environment.TickCount64;
            if (now >= this.nextPanelScanTick)
            {
                this.nextPanelScanTick = now + 250;
                this.panelRows.Clear();
                var flags = System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
                var h = Core.Process.GetType().GetProperty("Handle", flags)?.GetValue(Core.Process);
                var rmOff = h?.GetType().GetMethod("ReadMemory", flags, new[] { typeof(IntPtr) })
                    ?.MakeGenericMethod(typeof(GameOffsets.Objects.UiElement.UiElementBaseOffset));
                var rvPtr = h?.GetType().GetMethod("ReadStdVector", flags, new[] { typeof(GameOffsets.Natives.StdVector) })
                    ?.MakeGenericMethod(typeof(IntPtr));
                var root = Core.States.InGameStateObject.GameUi.Address;
                if (h != null && rmOff != null && rvPtr != null && root != IntPtr.Zero)
                {
                    bool TryKids(IntPtr addr, out IntPtr[] kids)
                    {
                        kids = [];
                        if (addr == IntPtr.Zero) return false;
                        if (rmOff.Invoke(h, new object[] { addr }) is not GameOffsets.Objects.UiElement.UiElementBaseOffset off) return false;
                        if (addr != root && !GameOffsets.Objects.UiElement.UiElementBaseFuncs.IsVisibleChecker(off.Flags)) return false;
                        kids = rvPtr.Invoke(h, new object[] { off.ChildrensPtr }) as IntPtr[] ?? [];
                        return true;
                    }

                    var parents = new Dictionary<IntPtr, IntPtr>();
                    var q = new Queue<IntPtr>();
                    q.Enqueue(root);
                    IntPtr title = IntPtr.Zero;
                    while (q.Count > 0 && parents.Count < 8000)
                    {
                        var cur = q.Dequeue();
                        if (!TryKids(cur, out var kids)) continue;
                        var txt = GameHelper.RemoteObjects.UiElement.UiElementBase.ReadLabelText(cur).Split('\n')[0].Trim();
                        if (string.Equals(txt, "Runeshape Combinations", StringComparison.OrdinalIgnoreCase) ||
                            string.Equals(txt, "Рунотворческие комбинации", StringComparison.OrdinalIgnoreCase))
                        {
                            title = cur;
                            break;
                        }
                        foreach (var c in kids)
                            if (c != IntPtr.Zero && parents.TryAdd(c, cur)) q.Enqueue(c);
                    }

                    if (title != IntPtr.Zero)
                    {
                        var win = title;
                        for (int i = 0; i < 4 && parents.TryGetValue(win, out var up) && up != root; i++) win = up;
                        this.panelWinAddr = title;
                        var parsed = new List<(IntPtr Addr, string Reward, double Chaos, float RuneW)>();
                        float maxW = 0f;
                        var seen = new HashSet<IntPtr>();
                        q.Clear();
                        q.Enqueue(win);
                        while (q.Count > 0 && seen.Count < 2000)
                        {
                            var cur = q.Dequeue();
                            if (cur == IntPtr.Zero || !seen.Add(cur) || !TryKids(cur, out var kids)) continue;
                            var txt = GameHelper.RemoteObjects.UiElement.UiElementBase.ReadLabelText(cur).Split('\n')[0].Trim();
                            if (cur != title && txt.Length > 0 && !txt.StartsWith("[dnt-", StringComparison.Ordinal) && !txt.StartsWith("Skill:", StringComparison.Ordinal))
                            {
                                int qty = 1;
                                string reward = txt;
                                var en = System.Text.RegularExpressions.Regex.Match(txt, @"^(\d{1,3})x\s+(.+)$");
                                var ru = System.Text.RegularExpressions.Regex.Match(txt, @"^(.+?)\s*\((\d{1,3})\)$");
                                if (en.Success) { qty = Math.Max(1, int.Parse(en.Groups[1].Value)); reward = en.Groups[2].Value.Trim(); }
                                else if (ru.Success) { reward = ru.Groups[1].Value.Trim(); qty = Math.Max(1, int.Parse(ru.Groups[2].Value)); }
                                double totalChaos = this.prices.TryGetChaosPrice(reward, out var unit) ? unit * qty : 0;
                                float rw = 0f;
                                if (this.Settings.PlannerMode == 2)
                                {
                                    foreach (var r in this.catalog.Recipes)
                                    {
                                        if (areaLevel < r.MinLevel || areaLevel > r.MaxLevel) continue;
                                        if (!string.Equals(r.RewardName, reward, StringComparison.OrdinalIgnoreCase)) continue;
                                        foreach (var ri in r.RuneIndices)
                                            if ((uint)ri < (uint)this.catalog.RuneWeightsByIndex.Length)
                                                rw = MathF.Max(rw, this.catalog.RuneWeightsByIndex[ri]);
                                    }
                                    if (rw > maxW) maxW = rw;
                                }
                                if (totalChaos > 0 || rw > 0f)
                                    parsed.Add((cur, reward, totalChaos, rw));
                            }
                            foreach (var c in kids) q.Enqueue(c);
                        }

                        foreach (var p in parsed)
                            this.panelRows.Add((p.Addr, p.Chaos, this.Settings.PlannerMode == 2 && maxW > 0f && MathF.Abs(p.RuneW - maxW) < 0.001f));
                    }
                }
            }

            if (this.panelRows.Count == 0) return;
            var uiParents = GameHelper.Plugin.PluginUiElementReflection.CreateParents();
            if (uiParents == null) return;
            var dl = ImGui.GetBackgroundDrawList();
            double minChaos = this.GetMinThresholdChaos();
            float clipTop = 0f, clipBottom = float.MaxValue;
            if (this.panelWinAddr != IntPtr.Zero)
            {
                var winEl = GameHelper.Plugin.PluginUiElementReflection.CreateUiElement(this.panelWinAddr, uiParents);
                if (winEl != null)
                {
                    var wPos = (Vector2)GameHelper.Plugin.PluginUiElementReflection.UiElementPositionProperty!.GetValue(winEl)!;
                    var wSize = (Vector2)GameHelper.Plugin.PluginUiElementReflection.UiElementSizeProperty!.GetValue(winEl)!;
                    if (wSize.Y > 0f) { clipTop = wPos.Y + wSize.Y + 4f; clipBottom = ImGui.GetIO().DisplaySize.Y - 40f; }
                }
            }
            foreach (var row in this.panelRows)
            {
                var el = GameHelper.Plugin.PluginUiElementReflection.CreateUiElement(row.Addr, uiParents);
                if (el == null) continue;
                var pos = (Vector2)GameHelper.Plugin.PluginUiElementReflection.UiElementPositionProperty!.GetValue(el)!;
                var size = (Vector2)GameHelper.Plugin.PluginUiElementReflection.UiElementSizeProperty!.GetValue(el)!;
                if (size.X <= 0f || pos == Vector2.Zero) continue;
                float midY = pos.Y + (size.Y * 0.5f);
                if (midY < clipTop || midY > clipBottom) continue;
                float y = pos.Y + ((size.Y - ImGui.GetFontSize()) * 0.5f);
                if (row.Chaos >= minChaos)
                {
                    string priceTxt = this.FormatRoundedPrice(row.Chaos);
                    var ts = ImGui.CalcTextSize(priceTxt);
                    var pPos = new Vector2(pos.X - ts.X - 14f, y);
                    dl.AddRectFilled(pPos - new Vector2(4f, 1f), pPos + ts + new Vector2(4f, 1f), 0xD0000000u, 3f);
                    dl.AddText(pPos, 0xFF00D7FFu, priceTxt);
                }
                if (row.IsBestRune)
                {
                    var bPos = new Vector2(pos.X + size.X + 8f, y);
                    var bs = ImGui.CalcTextSize("[BEST]");
                    dl.AddRectFilled(bPos - new Vector2(4f, 1f), bPos + bs + new Vector2(4f, 1f), 0xD0000000u, 3f);
                    dl.AddText(bPos, 0xFF00FF7Fu, "[BEST]");
                }
            }
        }


        private void DrawRecipesWindow(int areaLevel)
        {
            if (!this.Settings.ShowRecipesWindowOnMapEnter || this.nodes.Count == 0 || this.prices == null) return;
            if (!ImGui.Begin("Runeseeker Recipes", ImGuiWindowFlags.AlwaysAutoResize)) { ImGui.End(); return; }
            bool showIds = this.Settings.ShowIdsOnRemnants;
            if (ImGui.Checkbox("Show #ID", ref showIds)) { this.Settings.ShowIdsOnRemnants = showIds; this.SaveSettings(); }
            ImGui.SameLine();
            bool showMini = this.Settings.ShowMarkersOnMinimap;
            if (ImGui.Checkbox("Minimap", ref showMini)) { this.Settings.ShowMarkersOnMinimap = showMini; this.SaveSettings(); }
            double minChaos = this.GetMinThresholdChaos();
            var groups = new List<(uint EntityId, float MaxW, List<(ExpeditionRecipe Recipe, double Chaos, float RuneW)> Items)>();
            foreach (var node in this.nodes)
            {
                var matched = new List<(ExpeditionRecipe Recipe, double Chaos, float RuneW)>();
                float maxW = 0f;
                foreach (var r in this.catalog.Recipes)
                {
                    if (!RecipeCatalog.Matches(r, areaLevel, node.Sockets, node.AnchorRuneIdx, node.AnchorSlot)) continue;
                    if (node.LockedRuneNames is { Length: > 0 })
                    {
                        if (r.RuneIndices.Length != node.LockedRuneNames.Length) continue;
                        bool sameRunes = true;
                        for (int s = 0; s < r.RuneIndices.Length; s++)
                        {
                            string catName = (uint)r.RuneIndices[s] < (uint)this.catalog.RuneNames.Count
                                ? this.catalog.RuneNames[r.RuneIndices[s]]
                                : string.Empty;
                            string memName = node.LockedRuneNames[s];
                            if (memName.Length == 0 ||
                                (!memName.Contains(catName, StringComparison.OrdinalIgnoreCase) &&
                                 !catName.Contains(memName, StringComparison.OrdinalIgnoreCase)))
                            {
                                sameRunes = false;
                                break;
                            }
                        }
                        if (!sameRunes) continue;
                    }
                    if (!this.prices.TryGetChaosPrice(r.RewardName, out var c) || c < minChaos) continue;
                    float rw = 0f;
                    foreach (var rIdx in r.RuneIndices)
                        if ((uint)rIdx < (uint)this.catalog.RuneWeightsByIndex.Length)
                            rw = MathF.Max(rw, this.catalog.RuneWeightsByIndex[rIdx]);
                    if (rw > maxW) maxW = rw;
                    matched.Add((r, c, rw));
                }
                if (matched.Count == 0) continue;
                matched.Sort((a, b) => b.Chaos.CompareTo(a.Chaos));
                groups.Add((node.EntityId, maxW, matched));
            }
            groups.Sort((a, b) => b.Items[0].Chaos.CompareTo(a.Items[0].Chaos));
            foreach (var group in groups)
            {
                var best = group.Items[0];
                if (!ImGui.CollapsingHeader($"#{group.EntityId} | {best.Recipe.RewardName} ({this.FormatRoundedPrice(best.Chaos)})###rem_{group.EntityId}")) continue;
                foreach (var item in group.Items)
                {
                    string tag = this.Settings.PlannerMode == 2 && group.MaxW > 0f && MathF.Abs(item.RuneW - group.MaxW) < 0.001f
                        ? "[BEST] "
                        : string.Empty;
                    ImGui.Text($"  {tag}{this.FormatRoundedPrice(item.Chaos)} - {item.Recipe.RewardName} [{item.Recipe.RuneSummary}]");
                }
            }
            ImGui.End();
        }

