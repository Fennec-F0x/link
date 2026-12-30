namespace Runeseeker
{
    using GameHelper;
    using GameHelper.Plugin;
    using GameHelper.RemoteObjects.Components;
    using GameHelper.RemoteObjects.States;
    using GameHelper.RemoteObjects.States.InGameStateObjects;
    using GameHelper.Settings;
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
        private readonly Dictionary<uint, ExpeditionNode> knownNodesById = new();
        private readonly List<uint> placedOrder = new();
        private readonly Stack<RefPlan> planHistory = new();
        private Vector2[] lastPlanPlaced = Array.Empty<Vector2>();
        private string lastReplanStatus = "init";
        private string deepCompareText = "not run";
        private byte[] lastGrid = Array.Empty<byte>();
        private int lastBpr, lastMaxK;
        private float lastRangeL, lastRadiusR;
        private bool lastDupRunic;
        private readonly List<Vector2> safeZonePoly = new();
        private Vector2 safeZoneKeyCenter = new(float.MinValue, float.MinValue);
        private readonly ChainPlanner rollbackPlanner = new();
        private readonly Dictionary<uint, bool> prevRerolledById = new();
        private readonly Dictionary<uint, long> pendingRerollCheckAt = new();
        private string rollbackAlertText = string.Empty;
        private long rollbackAlertUntilTick;
        private bool? lastAppliedLogbook;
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
            this.knownNodesById.Clear();
            this.placedOrder.Clear();
            this.planHistory.Clear();
            this.lastPlanPlaced = Array.Empty<Vector2>();
            this.safeZonePoly.Clear();
            this.safeZoneKeyCenter = new Vector2(float.MinValue, float.MinValue);
            this.prevRerolledById.Clear();
            this.pendingRerollCheckAt.Clear();
            this.rollbackAlertText = string.Empty;
            this.rollbackAlertUntilTick = 0;
            this.lastAppliedLogbook = null;
            this.seenDetonatorsById.Clear();
            this.cachedDetonatorPos = Vector2.Zero;
            this.chargesLabelAddr = IntPtr.Zero;
            this.nextChargesScanTick = 0;
            this.initialMaxCharges = 0;
            this.hasDetonator = false;
            this.forceRebuild = true;
            this.lastSleepScanPos = new Vector2(float.MinValue, float.MinValue);
        }

        private RefPlan BuildRefPlan(float radiusR)
        {
            float rSq = radiusR * radiusR * 0.9025f;
            var pts = new Waypoint[this.planner.ActivePath.Count];
            for (int i = 0; i < this.planner.ActivePath.Count; i++)
            {
                var p = this.planner.ActivePath[i];
                var ids = new List<uint>();
                for (int n = 0; n < this.nodes.Count; n++)
                    if (Vector2.DistanceSquared(p, this.nodes[n].GridPos) <= rSq)
                        ids.Add(this.nodes[n].EntityId);
                pts[i] = new Waypoint((int)MathF.Round(p.X), (int)MathF.Round(p.Y), ids.ToArray());
            }
            return new RefPlan(pts, this.placedCoords.Count);
        }

        private void IngestEntity(uint id, Entity e, int areaLevel)
        {
            if (id >= 0x40000000 || e.Path == PolePath) return;
            if (!e.TryGetComponent<Render>(out var render)) return;
            var pos = new Vector2(render.GridPosition.X, render.GridPosition.Y);
            if (e.Path == DetonatorPath) { this.seenDetonatorsById[id] = pos; this.detonatorPos = pos; this.hasDetonator = true; return; }
            if (!e.IsValid) return;
            if (e.Path == ExplosivePath) { this.placed.Add((id, pos)); return; }
            if (e.Path != RemnantPath || !this.socketReader.TryRead(e, out var st)) return;
            if (st.ActivatedState >= 5) { this.knownNodesById.Remove(id); return; }
            if (st.UsedFallback && this.knownNodesById.ContainsKey(id)) return;
            float bestVal = 0f, carry = 0f;
            ulong carryMask = 0;
            double bestCarryChaos = 0;
            foreach (var r in this.catalog.Recipes)
            {
                if (!RecipeCatalog.Matches(r, areaLevel, st.Sockets, st.AnchorRuneIdx, st.AnchorSlot)) continue;
                if (st.IsRerolled && st.LockedRuneNames is { Length: > 0 })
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
                double rChaos = 0;
                if (this.prices != null && this.prices.TryGetChaosPrice(r.RewardName, out var rc))
                {
                    double totalRc = rc * r.RewardCount;
                    if (totalRc >= this.GetMinThresholdChaos())
                    {
                        rChaos = totalRc;
                        bestVal = MathF.Max(bestVal, (float)totalRc);
                    }
                }
                if (sumW > carry || (MathF.Abs(sumW - carry) < 0.001f && rChaos > bestCarryChaos))
                {
                    carry = sumW;
                    carryMask = slotBits;
                    bestCarryChaos = rChaos;
                }
            }
            this.nodes.Add(new ExpeditionNode(
                id, pos, bestVal, carry,
                this.Settings.ConsiderRerolls && !st.IsRerolled,
                false, st.Sockets, st.AnchorRuneIdx, st.AnchorSlot, st.LockedRuneNames,
                this.ScoreReward(bestVal), carryMask, st.IsRerolled));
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

        private int ComputeNodesSignature(float rangeL, float radiusR)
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
                hc.Add(n.CarryRunesMask);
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
            hc.Add(this.Settings.MaxBlockedLineCells);
            hc.Add(this.Settings.BeamWidth);
            hc.Add(this.Settings.ReplanMode);
            hc.Add((int)MathF.Round(rangeL * 10f));
            hc.Add((int)MathF.Round(radiusR * 10f));
            return hc.ToHashCode();
        }

        private int ReadRemainingCharges(int fallbackMax)
        {

            if (this.chargesLabelAddr != IntPtr.Zero)
            {
                var scr = ImGui.GetIO().DisplaySize;
                int hi = Math.Max(fallbackMax, 40);
                if (GameHelper.Plugin.PluginUiElementReflection.TryGetAbsoluteRect(this.chargesLabelAddr, out var rp, out _) && rp.X >= scr.X * 0.45f && rp.Y >= scr.Y * 0.78f && int.TryParse(GameHelper.RemoteObjects.UiElement.UiElementBase.ReadLabelText(this.chargesLabelAddr).Split('\n')[0].Trim(), out int left) && left >= 0 && left <= hi && (this.placedOrder.Count == 0 || this.initialMaxCharges <= 0 || left < this.initialMaxCharges))
                    return left;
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
            var root = Core.States.InGameStateObject.GameUi.Address;
            if (h == null || rmOff == null || rvPtr == null || root == IntPtr.Zero)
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
                    if (GameHelper.Plugin.PluginUiElementReflection.TryGetAbsoluteRect(cur, out var pos, out _) &&
                        pos.X >= disp.X * 0.45f && pos.Y >= disp.Y * 0.78f)
                    {
                        foundHud.Add((pos.X, cur, val));
                    }
                }

                var kids = rvPtr.Invoke(h, new object[] { off.ChildrensPtr }) as IntPtr[] ?? [];
                foreach (var c in kids)
                    if (c != IntPtr.Zero) q.Enqueue(c);
            }
            if (foundHud.Count == 0) return -1;
            foundHud.Sort(static (a, b) => a.X.CompareTo(b.X));
            if (this.placedOrder.Count > 0 && this.initialMaxCharges > 0)
            {
                int expected = Math.Max(0, this.initialMaxCharges - this.placedOrder.Count);
                int byPlaced = foundHud.FindIndex(x => x.Val == expected);
                if (byPlaced >= 0)
                {
                    this.chargesLabelAddr = foundHud[byPlaced].Addr;
                    return foundHud[byPlaced].Val;
                }
            }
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
            if (this.seenDetonatorsById.Count > 0 && this.placedOrder.Count == 0)
            {
                float bestDetDist = float.MaxValue;
                foreach (var dp in this.seenDetonatorsById.Values)
                {
                    float dSq = Vector2.DistanceSquared(playerGrid, dp);
                    if (dSq < bestDetDist) { bestDetDist = dSq; this.detonatorPos = dp; }
                }
                this.hasDetonator = true;
            }

            var areaDetails = Core.States.InGameStateObject.CurrentWorldInstance.AreaDetails;
            if (!areaDetails.IsTown && !areaDetails.IsHideout && this.lastAppliedLogbook != isLogbook)
            {
                this.lastAppliedLogbook = isLogbook;
                string targetName = isLogbook ? this.Settings.LogbookProfileName : this.Settings.MapProfileName;
                if (!string.IsNullOrWhiteSpace(targetName) && this.Settings.SavedProfiles.TryGetValue(targetName, out var prof) && prof.Length >= 7)
                {
                    this.Settings.ActiveProfile = targetName;
                    this.Settings.PlannerMode = prof[0];
                    this.Settings.Mode2Strategy = prof[1];
                    this.Settings.IncludeRewardTiers = prof[2] != 0;
                    this.Settings.FullRebuildNoPenalty = prof[3] != 0;
                    this.Settings.IgnoreWavesInUniqueMode = prof[4] != 0;
                    this.Settings.ConsiderRerolls = prof[5] != 0;
                    this.Settings.MinFinalSockets = prof[6];
                    this.SaveSettings();
                    this.forceRebuild = true;
                }
            }


            if (this.hasDetonator && Vector2.DistanceSquared(this.detonatorPos, this.cachedDetonatorPos) > 10000f)
            {
                this.cachedDetonatorPos = this.detonatorPos;
                this.chargesLabelAddr = IntPtr.Zero;
                this.nextChargesScanTick = 0;
                this.initialMaxCharges = 0;
                this.knownPlaced.Clear();
                this.placedOrder.Clear();
                this.knownNodesById.Clear();
                this.forceRebuild = true;
            }

            foreach (var cur in this.nodes)
                this.knownNodesById[cur.EntityId] = cur;
            this.nodes.Clear();
            this.nodes.AddRange(this.knownNodesById.Values);
            this.nodes.Sort(static (left, right) => left.EntityId.CompareTo(right.EntityId));
            if (this.hasDetonator)
            {
                int reachK = this.initialMaxCharges > 0 ? this.initialMaxCharges : maxK;
                float maxReachSq = (reachK * rangeL + radiusR) * (reachK * rangeL + radiusR);
                bool BelongsToActive(Vector2 pos)
                {
                    float activeSq = Vector2.DistanceSquared(pos, this.detonatorPos);
                    if (activeSq > maxReachSq)
                        return false;
                    foreach (var dp in this.seenDetonatorsById.Values)
                        if (Vector2.DistanceSquared(pos, dp) + 1f < activeSq)
                            return false;
                    return true;
                }
                this.nodes.RemoveAll(n => !BelongsToActive(n.GridPos));
                this.placed.RemoveAll(p => !BelongsToActive(p.Pos));
            }
            foreach (var item in this.placed)
            {
                if (!this.knownPlaced.ContainsKey(item.Id))
                    this.placedOrder.Add(item.Id);
                this.knownPlaced[item.Id] = item.Pos;
            }


            int remCharges = this.ReadRemainingCharges(maxK);
            int placedNow = -1;


            if (remCharges >= 0)
            {
                if (remCharges > this.initialMaxCharges)
                    this.initialMaxCharges = remCharges;
                placedNow = Math.Max(0, this.initialMaxCharges - remCharges);
            }


            int effectiveMaxK = this.initialMaxCharges > 0 ? this.initialMaxCharges : maxK;

            if (placedNow >= 0)
            {
                while (this.placedOrder.Count > placedNow)
                {
                    uint lastId = this.placedOrder[^1];
                    this.placedOrder.RemoveAt(this.placedOrder.Count - 1);
                    this.knownPlaced.Remove(lastId);
                }
            }
            this.placedCoords.Clear();
            foreach (var pid in this.placedOrder)
                this.placedCoords.Add(this.knownPlaced[pid]);

            int sig = this.ComputeNodesSignature(rangeL, radiusR);
            bool sigChanged = sig != this.lastNodesSig;
            if ((isLogbook || this.hasDetonator) && !this.Settings.PauseAutoRebuild && (this.forceRebuild || sigChanged))
            {
                this.lastNodesSig = sig;
                this.lastGrid = grid;
                this.lastBpr = bpr;
                this.lastMaxK = effectiveMaxK;
                this.lastRangeL = rangeL;
                this.lastRadiusR = radiusR;
                this.lastDupRunic = dupRunic;
                bool resetPlan = this.forceRebuild;
                this.forceRebuild = false;
                int prefixLen = 0;
                while (prefixLen < this.placedCoords.Count && prefixLen < this.lastPlanPlaced.Length &&
                       Vector2.DistanceSquared(this.placedCoords[prefixLen], this.lastPlanPlaced[prefixLen]) < 1f) prefixLen++;
                while (this.planHistory.Count > 1 && this.planHistory.Peek().AtCount > prefixLen) this.planHistory.Pop();
                if (resetPlan) { this.planHistory.Clear(); this.lastReplanStatus = "reset"; }
                var rw = this.catalog.RuneWeightsByIndex;
                if (this.Settings.ReplanMode == 2 || this.planHistory.Count == 0)
                {
                    this.planner.Solve(this.detonatorPos, this.nodes, this.placedCoords, effectiveMaxK, rangeL, radiusR, grid, bpr, this.Settings, dupRunic, rw, null, StepSource.Fan);
                    this.planHistory.Push(this.BuildRefPlan(radiusR));
                }
                else if (this.Settings.ReplanMode == 1)
                    this.planner.Solve(this.detonatorPos, this.nodes, this.placedCoords, effectiveMaxK, rangeL, radiusR, grid, bpr, this.Settings, dupRunic, rw, this.planHistory.Peek(), StepSource.Plan);
                else
                {
                    var basePlan = this.planHistory.Peek();
                    this.planner.Solve(this.detonatorPos, this.nodes, this.placedCoords, effectiveMaxK, rangeL, radiusR, grid, bpr, this.Settings, dupRunic, rw, basePlan, StepSource.Plan);
                    var savedPts = new List<Vector2>(this.planner.ActivePath);
                    float savedScore = this.planner.LastNetScore;
                    this.planner.Solve(this.detonatorPos, this.nodes, this.placedCoords, effectiveMaxK, rangeL, radiusR, grid, bpr, this.Settings, dupRunic, rw, basePlan, StepSource.Fan | StepSource.Plan);
                    if (savedScore > 0f && this.planner.LastNetScore <= savedScore * 1.03f)
                    { this.planner.RestorePath(savedPts, savedScore); this.lastReplanStatus = $"kept plan (saved {savedScore:F1} vs {this.planner.LastNetScore:F1})"; }
                    else { this.planHistory.Push(this.BuildRefPlan(radiusR)); this.lastReplanStatus = $"updated plan ({savedScore:F1} -> {this.planner.LastNetScore:F1})"; }
                }
                this.lastPlanPlaced = this.placedCoords.ToArray();
                int nextIdx = this.placedCoords.Count;
                if (this.Settings.ShowSafeClickZone && nextIdx < this.planner.ActivePath.Count && this.lastGrid.Length > 0)
                {
                    var target = this.planner.ActivePath[nextIdx];
                    if (Vector2.DistanceSquared(target, this.safeZoneKeyCenter) > 0.25f)
                    {
                        this.safeZoneKeyCenter = target;
                        var prev = nextIdx > 0 ? this.placedCoords[nextIdx - 1] : this.detonatorPos;
                        Vector2? next = nextIdx + 1 < this.planner.ActivePath.Count ? this.planner.ActivePath[nextIdx + 1] : null;
                        ulong used = 0;
                        float rSq = this.lastRadiusR * this.lastRadiusR;
                        for (int p = 0; p < nextIdx; p++)
                            for (int n = 0; n < this.nodes.Count && n < 64; n++)
                                if (Vector2.DistanceSquared(this.placedCoords[p], this.nodes[n].GridPos) <= rSq)
                                    used |= 1UL << n;
                        this.planner.ComputeSafeZone(prev, target, next, this.nodes, used, this.lastRangeL, this.lastRadiusR, this.lastGrid, this.lastBpr, this.Settings.MaxBlockedLineCells, this.safeZonePoly);
                    }
                }
                else if (nextIdx >= this.planner.ActivePath.Count)
                    this.safeZonePoly.Clear();

                long nowTick = Environment.TickCount64;
                if (this.placedCoords.Count == 0)
                {
                    this.pendingRerollCheckAt.Clear();
                    this.rollbackAlertText = string.Empty;
                    this.rollbackAlertUntilTick = 0;
                }
                for (int n = 0; n < this.nodes.Count; n++)
                {
                    var nd = this.nodes[n];
                    if (this.prevRerolledById.TryGetValue(nd.EntityId, out bool wasRerolled) && !wasRerolled && nd.IsRerolled && this.placedCoords.Count > 0)
                        this.pendingRerollCheckAt[nd.EntityId] = nowTick + 500;
                    this.prevRerolledById[nd.EntityId] = nd.IsRerolled;
                }
                if (this.pendingRerollCheckAt.Count > 0 && this.lastGrid.Length > 0)
                {
                    List<uint>? ready = null;
                    foreach (var kv in this.pendingRerollCheckAt)
                        if (nowTick >= kv.Value) (ready ??= new List<uint>()).Add(kv.Key);
                    if (ready != null)
                    {
                        foreach (var rid in ready)
                        {
                            this.pendingRerollCheckAt.Remove(rid);
                            int rIdx = this.nodes.FindIndex(x => x.EntityId == rid);
                            if (rIdx < 0 || this.placedCoords.Count == 0) continue;
                            float maxRuneW = 0f;
                            ulong rMask = this.nodes[rIdx].CarryRunesMask;
                            for (int b = 0; b < 64 && b < this.catalog.RuneWeightsByIndex.Length; b++)
                                if ((rMask & (1UL << b)) != 0)
                                    maxRuneW = MathF.Max(maxRuneW, this.catalog.RuneWeightsByIndex[b]);
                            if (maxRuneW < this.Settings.RollbackTriggerRuneWeight) continue;
                            this.rollbackPlanner.Solve(this.detonatorPos, this.nodes, Array.Empty<Vector2>(), this.lastMaxK, this.lastRangeL, this.lastRadiusR, this.lastGrid, this.lastBpr, this.Settings, this.lastDupRunic, this.catalog.RuneWeightsByIndex, null, StepSource.Fan);
                            float curScore = this.planner.LastNetScore;
                            float freshScore = this.rollbackPlanner.LastNetScore;
                            float gainScore = freshScore - curScore;
                            float gainPct = curScore > 0f ? (gainScore / curScore) * 100f : 0f;
                            if (curScore > 0f && gainPct >= this.Settings.RollbackMinGainPercent && gainScore >= this.Settings.RollbackMinGainScore)
                            {
                                this.rollbackAlertText = $"Rollback 0/15: +{gainScore:F1} (+{gainPct:F1}%) [{curScore:F1} -> {freshScore:F1}]";
                                this.rollbackAlertUntilTick = nowTick + 8000;
                                if (this.Settings.RollbackAlertSound)
                                {
                                    try
                                    {
                                        string asmDir = System.IO.Path.GetDirectoryName(typeof(Runeseeker).Assembly.Location) ?? string.Empty;
                                        string wav = System.IO.Path.Combine(asmDir, "rollback.wav");
                                        if (!System.IO.File.Exists(wav))
                                            wav = System.IO.Path.Combine(AppContext.BaseDirectory, "Plugins", "Runeseeker", "rollback.wav");
                                        if (System.IO.File.Exists(wav)) PlaySound(wav, IntPtr.Zero, 0x00020003u);
                                        else PlaySound("SystemExclamation", IntPtr.Zero, 0x00010001u);
                                    }
                                    catch { }
                                }
                            }
                        }
                    }
                }

            }
        }

        [DllImport("user32.dll")]
        private static extern IntPtr GetForegroundWindow();

        [DllImport("user32.dll")]
        private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);

        [DllImport("winmm.dll", CharSet = CharSet.Unicode)]
        private static extern bool PlaySound(string? pszSound, IntPtr hmod, uint fdwSound);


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
                ImGui.Text($"ReplanMode={this.Settings.ReplanMode} | Last={this.lastReplanStatus}");
                if (this.rollbackAlertText.Length > 0)
                    ImGui.TextColored(new Vector4(1f, 0.85f, 0.2f, 1f), this.rollbackAlertText);
                ImGui.Text($"Mode={this.Settings.PlannerMode} | Strat={this.Settings.Mode2Strategy} | Tiers={this.Settings.IncludeRewardTiers} | FullRebuild={this.Settings.FullRebuildNoPenalty}");
                ImGui.Text($"IgnoreWaves={this.Settings.IgnoreWavesInUniqueMode} | Rerolls={this.Settings.ConsiderRerolls} | Thr={this.Settings.RerollExpectedValue:F2} | MinFinal={this.Settings.MinFinalSockets}");
            }
            if (ImGui.CollapsingHeader($"Remnants ({this.nodes.Count})"))
            {
                foreach (var n in this.nodes)
                {
                    int waves = Math.Max(1, n.Sockets - 1);
                    if (ImGui.TreeNode($"#{n.EntityId} | S={n.Sockets} (W={waves}) | CarryW={n.CarryRuneWeight:F1} | Plan={n.PlanScore:F1} | {(n.IsRerolled ? "locked" : (n.LockedRuneNames != null ? "picked" : "raw"))}##sum_{n.EntityId}"))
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
            if (Environment.TickCount64 < this.rollbackAlertUntilTick && this.rollbackAlertText.Length > 0)
            {
                var fg = ImGui.GetForegroundDrawList();
                var ts = ImGui.CalcTextSize(this.rollbackAlertText);
                var ap = new Vector2((ImGui.GetIO().DisplaySize.X - ts.X) * 0.5f, 110f);
                fg.AddRectFilled(ap - new Vector2(10f, 6f), ap + ts + new Vector2(10f, 6f), 0xE6101018u, 5f);
                fg.AddRect(ap - new Vector2(10f, 6f), ap + ts + new Vector2(10f, 6f), 0xFF33D9FFu, 5f, ImDrawFlags.None, 1.5f);
                fg.AddText(ap, 0xFF33D9FFu, this.rollbackAlertText);
            }

            int nextIdx = this.placedCoords.Count;
            var prev = nextIdx > 0 && nextIdx <= this.planner.ActivePath.Count
                ? ToScreen(this.planner.ActivePath[nextIdx - 1])
                : ToScreen(this.detonatorPos);
            for (int i = nextIdx; i < this.planner.ActivePath.Count; i++)
            {
                var pt = this.planner.ActivePath[i];
                if (i == nextIdx && this.Settings.ShowSafeClickZone && this.safeZonePoly.Count >= 3)
                {
                    var sum = Vector2.Zero;
                    for (int k = 0; k < this.safeZonePoly.Count; k++)
                        sum += this.safeZonePoly[k];
                    pt = sum / this.safeZonePoly.Count;
                }
                var cur = ToScreen(pt);
                var edge = ToScreen(pt + new Vector2(radiusR, 0f));
                bool isNext = i == nextIdx;
                uint col = isNext ? 0xFF00FF7Fu : 0x60FFE500u;
                dl.AddLine(prev, cur, col, isNext ? 3.5f : 1.5f);
                dl.AddCircle(cur, Vector2.Distance(cur, edge), col, 48, isNext ? 3f : 1.5f);
                if (isNext && this.Settings.ShowSafeClickZone && this.safeZonePoly.Count >= 3)
                {
                    for (int k = 0; k < this.safeZonePoly.Count; k++)
                    {
                        var p0 = this.safeZonePoly[k];
                        var p1 = this.safeZonePoly[(k + 1) % this.safeZonePoly.Count];
                        dl.AddLine(ToScreen(p0), ToScreen(p1), 0xAAFFE066u, 1.5f);
                    }
                }

                dl.AddCircleFilled(cur, isNext ? 7f : 4f, col);
                dl.AddText(new Vector2(cur.X + 9f, cur.Y - 9f), isNext ? 0xFF00FF7Fu : 0xCCFFFFFFu, $"{i + 1}");
                prev = cur;
            }


