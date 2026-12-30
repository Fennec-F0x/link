namespace Runeseeker
{
    using System;
    using System.Collections.Generic;
    using System.Numerics;

    public readonly record struct ExpeditionNode(
        uint EntityId,
        Vector2 GridPos,
        float ValueScore,
        float CarryRuneWeight,
        bool CanReroll,
        bool IsChest,
        int Sockets = 0,
        int AnchorRuneIdx = -1,
        int AnchorSlot = -1,
        string[]? LockedRuneNames = null,
        float PlanScore = -1f,
        ulong CarryRunesMask = 0,
        bool IsRerolled = false);


    public readonly record struct BlastCandidate(Vector2 GridPos, ulong CoverMask);
    public readonly record struct Waypoint(int X, int Y, uint[] PlannedIds);

    public sealed record RefPlan(Waypoint[] Points, int AtCount);

    [Flags]
    public enum StepSource
    {
        Fan = 1,
        Plan = 2,
    }


    public sealed class ChainPlanner
    {
        private readonly List<BlastCandidate> candidates = new(256);
        private readonly List<Vector2> activePath = new(16);
        private readonly HashSet<long> closedDoors = new();
        private bool doorsBuilt;
        public IReadOnlyList<Vector2> ActivePath => this.activePath;
        public float LastNetScore { get; private set; }
        public double LastSolveMs { get; private set; }
        public int LastDiverge { get; private set; }
        public void Clear()
        {
            this.candidates.Clear();
            this.activePath.Clear();
            this.closedDoors.Clear();
            this.doorsBuilt = false;
        }

        public void RestorePath(IEnumerable<Vector2> pts, float netScore)
        {
            this.activePath.Clear();
            this.activePath.AddRange(pts);
            this.LastNetScore = netScore;
        }

        public void ComputeSafeZone(
    Vector2 prevPos, Vector2 center, Vector2? nextPos, IReadOnlyList<ExpeditionNode> nodes,
    ulong alreadyUsedMask, float placeRange, float blastRadius, byte[] grid, int bpr,
    int maxBlocked, List<Vector2> outPoly)
        {
            outPoly.Clear();
            float rangeSq = placeRange * placeRange;
            float rSq = blastRadius * blastRadius;
            ulong baseNew = BuildCoverMask(center, nodes, rSq) & ~alreadyUsedMask;
            bool Ok(Vector2 pt)
            {
                if (!this.IsWalkable((int)MathF.Round(pt.X), (int)MathF.Round(pt.Y), grid, bpr)) return false;
                if (Vector2.DistanceSquared(prevPos, pt) > rangeSq || !this.CheckLine(prevPos, pt, grid, bpr, maxBlocked)) return false;
                if (nextPos is { } np && (Vector2.DistanceSquared(pt, np) > rangeSq || !this.CheckLine(pt, np, grid, bpr, maxBlocked))) return false;
                return (BuildCoverMask(pt, nodes, rSq) & ~alreadyUsedMask) == baseNew;
            }
            if (!Ok(center)) return;
            float maxDist = placeRange * 0.5f;
            for (int i = 0; i < 32; i++)
            {
                float ang = i * (MathF.Tau / 32f);
                var dir = new Vector2(MathF.Cos(ang), MathF.Sin(ang));
                Vector2 best = center;
                for (float d = 2f; d <= maxDist; d += 2f)
                {
                    var cand = center + (dir * d);
                    if (!Ok(cand)) break;
                    best = cand;
                }
                outPoly.Add(best);
            }
        }


        public void SetClosedDoors(IEnumerable<(int X, int Y)> doors)
        {
            if (this.doorsBuilt) return;
            this.closedDoors.Clear();
            foreach (var (x, y) in doors)
                this.closedDoors.Add(((long)x << 32) | (uint)y);
            this.doorsBuilt = true;
        }

        private static bool IsWalkableWithMargin(Vector2 pos, byte[] grid, int bpr, int margin = 3)
        {
            if (bpr <= 0 || grid.Length == 0) return false;
            int cx = (int)pos.X, cy = (int)pos.Y;
            for (int dy = -margin; dy <= margin; dy += margin)
            {
                for (int dx = -margin; dx <= margin; dx += margin)
                {
                    int gx = cx + dx, gy = cy + dy;
                    int byteIdx = (gy * bpr) + (gx >> 1);
                    if (gx < 0 || gy < 0 || (uint)byteIdx >= (uint)grid.Length)
                        return false;
                    int nibble = (gx & 1) == 0 ? (grid[byteIdx] & 0xF) : (grid[byteIdx] >> 4);
                    if (nibble == 0)
                        return false;
                }
            }
            return true;
        }

        private bool IsWalkable(int x, int y, byte[] grid, int bytesPerRow)
        {
            if (x < 0 || y < 0 || bytesPerRow <= 0) return false;
            var byteIdx = y * bytesPerRow + (x >> 1);
            if (byteIdx >= grid.Length) return false;
            var cell = (x & 1) == 0 ? grid[byteIdx] & 0x0F : grid[byteIdx] >> 4;
            return cell > 0 && !this.closedDoors.Contains(((long)x << 32) | (uint)y);
        }
        private bool CheckLine(Vector2 a, Vector2 b, byte[] grid, int bytesPerRow, int maxBlocked = 0)
        {
            int x0 = (int)MathF.Round(a.X), y0 = (int)MathF.Round(a.Y);
            int x1 = (int)MathF.Round(b.X), y1 = (int)MathF.Round(b.Y);
            int dx = Math.Abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
            int dy = -Math.Abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
            int err = dx + dy, steps = Math.Max(dx, -dy), cur = 0;
            int blockedRun = 0;
            while (true)
            {
                if (cur > 2 && cur < steps - 2)
                {
                    if (!this.IsWalkable(x0, y0, grid, bytesPerRow))
                    {
                        if (++blockedRun > maxBlocked) return false;
                    }
                    else
                    {
                        blockedRun = 0;
                    }
                }
                if (x0 == x1 && y0 == y1) return true;
                int e2 = err << 1;
                if (e2 >= dy) { err += dy; x0 += sx; }
                if (e2 <= dx) { err += dx; y0 += sy; }
                cur++;
            }
        }

        private static ulong BuildCoverMask(Vector2 center, IReadOnlyList<ExpeditionNode> nodes, float radiusSq)
        {
            ulong mask = 0;
            int limit = Math.Min(nodes.Count, 64);
            for (int i = 0; i < limit; i++)
                if (Vector2.DistanceSquared(center, nodes[i].GridPos) <= radiusSq)
                    mask |= 1UL << i;
            return mask;
        }
        private void TryAddCandidate(Vector2 p, IReadOnlyList<ExpeditionNode> nodes, float rSq, byte[] grid, int bpr)
        {
            int cx = (int)MathF.Round(p.X), cy = (int)MathF.Round(p.Y);
            Vector2 best = p;
            bool found = this.IsWalkable(cx, cy, grid, bpr) && IsWalkableWithMargin(best, grid, bpr);
            for (int r = 1; !found && r <= 4; r++)
            {
                for (int dy = -r; !found && dy <= r; dy++)
                    for (int dx = -r; !found && dx <= r; dx++)
                    {
                        var cand = new Vector2(cx + dx, cy + dy);
                        if (this.IsWalkable(cx + dx, cy + dy, grid, bpr) && IsWalkableWithMargin(cand, grid, bpr))
                        { best = cand; found = true; }
                    }
            }
            if (!found) return;
            var mask = BuildCoverMask(best, nodes, rSq);
            if (mask != 0) this.candidates.Add(new BlastCandidate(best, mask));
        }


        private void BuildCandidates(IReadOnlyList<ExpeditionNode> nodes, float radius, byte[] grid, int bpr)
        {
            this.candidates.Clear();
            float rSq = radius * radius, twoRSq = 4f * rSq;
            int n = Math.Min(nodes.Count, 64);
            for (int i = 0; i < n; i++)
            {
                var a = nodes[i].GridPos;
                this.TryAddCandidate(a, nodes, rSq, grid, bpr);
                for (int j = i + 1; j < n; j++)
                {
                    var b = nodes[j].GridPos;
                    if (Vector2.DistanceSquared(a, b) > twoRSq) continue;
                    this.TryAddCandidate((a + b) * 0.5f, nodes, rSq, grid, bpr);
                    for (int k = j + 1; k < n; k++)
                    {
                        var c = nodes[k].GridPos;
                        if (Vector2.DistanceSquared(a, c) <= twoRSq && Vector2.DistanceSquared(b, c) <= twoRSq)
                            this.TryAddCandidate((a + b + c) / 3f, nodes, rSq, grid, bpr);
                    }
                }
            }
        }
        private struct BeamNode
        {
            public int ParentIdx;
            public int CandIdx;
            public int PlanPos;
            public int Step;
            public ulong UsedMask;
            public ulong CollectedRunesMask;
            public float CarryWeight;
            public float Score;
        }


        private readonly List<BeamNode> pool = new(2048);
        private readonly List<int> curLayer = new(256);
        private readonly List<int> nextLayer = new(1024);

        private int DivergeCount(int poolIdx, IReadOnlyList<Vector2> placed, float tolSq)
        {
            int m = placed.Count;
            if (m == 0) return 0;
            int step = this.pool[poolIdx].Step;
            int firstDiff = Math.Min(m, step) + 1;
            for (int idx = poolIdx; idx > 0; idx = this.pool[idx].ParentIdx)
            {
                int s = this.pool[idx].Step;
                if (s <= m && Vector2.DistanceSquared(this.candidates[this.pool[idx].CandIdx].GridPos, placed[s - 1]) > tolSq)
                    firstDiff = s;
            }
            return firstDiff <= m ? m - firstDiff + 1 : 0;
        }
        private static void EvalStep(
            ulong freshMask, IReadOnlyList<ExpeditionNode> nodes,
            ulong seenRunes, float carryBefore, int remSteps, int maxSteps,
            RuneseekerSettings cfg, IReadOnlyList<float> runeW,
            out float gain, out float addedCarry, out ulong nextRunes)
        {
            gain = 0f; addedCarry = 0f; nextRunes = seenRunes;
            for (int i = 0; freshMask != 0 && i < nodes.Count; i++)
            {
                if ((freshMask & (1UL << i)) == 0) continue;
                var n = nodes[i];
                gain += cfg.PlannerMode != 2 ? n.ValueScore : (cfg.IncludeRewardTiers && n.PlanScore >= 0f ? n.PlanScore : 0f);
                if (cfg.PlannerMode != 2) continue;
                int waves = (cfg.Mode2Strategy == 1 && cfg.IgnoreWavesInUniqueMode) ? 1 : Math.Max(1, n.Sockets - 1);
                ulong newBits = n.CarryRunesMask & ~nextRunes;
                nextRunes |= newBits;
                float freshW = 0f;
                for (int b = 0; newBits != 0 && b < 64; b++)
                    if ((newBits & (1UL << b)) != 0)
                    {
                        float rw = b < runeW.Count ? runeW[b] : 0f;
                        freshW += cfg.Mode2Strategy == 1 ? (rw > 0f ? 1f : 0f) : rw;
                    }
                float reroll = cfg.ConsiderRerolls && n.CanReroll
                    ? MathF.Max(0f, cfg.RerollExpectedValue - freshW) * (remSteps / (float)Math.Max(1, maxSteps))
                    : 0f;
                gain += ((carryBefore + freshW) * waves) + reroll;
                addedCarry += freshW;
            }
        }


        public void Solve(
            Vector2 detonator, IReadOnlyList<ExpeditionNode> nodes, IReadOnlyList<Vector2> placed,
            int maxCharges, float placeRange, float blastRadius, byte[] grid, int bpr,
            RuneseekerSettings cfg, bool duplicatedRunic, IReadOnlyList<float>? runeWeights = null,
            RefPlan? refPlan = null, StepSource stepSource = StepSource.Fan | StepSource.Plan,
            int beamOverride = 0, int fanLimit = 8)

        {
            var sw = System.Diagnostics.Stopwatch.StartNew();
            this.activePath.Clear();
            this.BuildCandidates(nodes, blastRadius, grid, bpr);
            float rSq = blastRadius * blastRadius;
            float stepLen = placeRange * 0.99f;
            void AddFanSteps(Vector2 startPos, Vector2 goalPos)

            {
                var delta = goalPos - startPos;
                if (delta.Length() <= placeRange) return;
                float theta = MathF.Atan2(delta.Y, delta.X);
                for (int layer = 0, count = 0; layer <= 8 && count < fanLimit; layer++)
                    foreach (float flip in layer == 0 ? [0f] : new[] { 1f, -1f })
                    {
                        var nextPt = startPos + (new Vector2(MathF.Cos(theta + (flip * layer * 0.24f)), MathF.Sin(theta + (flip * layer * 0.24f))) * stepLen);
                        if (count < fanLimit && this.IsWalkable((int)MathF.Round(nextPt.X), (int)MathF.Round(nextPt.Y), grid, bpr) && this.CheckLine(startPos, nextPt, grid, bpr, cfg.MaxBlockedLineCells) && !this.candidates.Exists(item => Vector2.DistanceSquared(item.GridPos, nextPt) < 324f))
                        { this.candidates.Add(new BlastCandidate(nextPt, BuildCoverMask(nextPt, nodes, rSq))); count++; }
                    }
            }

        const float MaxPull = 8f;
        void AddPlanSteps(Vector2 from, ulong usedMask, int planPos, List<(int CandIdx, int NextPlanPos)> outSteps)
        {
            if (refPlan == null || (stepSource & StepSource.Plan) == 0) return;
            for (int k = planPos + 1; k < refPlan.Points.Length; k++)
            {
                var w = refPlan.Points[k];
                float x = w.X, y = w.Y;
                float dx = x - from.X, dy = y - from.Y;
                float d = MathF.Sqrt((dx * dx) + (dy * dy));
                if (d > placeRange + MaxPull) continue;
                if (d > placeRange && d > 0.001f)
                {
                    x = from.X + (dx * placeRange / d);
                    y = from.Y + (dy * placeRange / d);
                        ulong plannedMask = 0;
                        if (w.PlannedIds is { Length: > 0 })
                            for (int n = 0; n < nodes.Count && n < 64; n++)
                                if (Array.IndexOf(w.PlannedIds, nodes[n].EntityId) >= 0)
                                    plannedMask |= 1UL << n;
                        ulong need = plannedMask & ~usedMask;
                        if ((BuildCoverMask(new Vector2(x, y), nodes, rSq) & need) != need) continue;

                    }
                    var pt = new Vector2(x, y);
                if (!this.CheckLine(from, pt, grid, bpr, cfg.MaxBlockedLineCells)) continue;
                int cIdx = this.candidates.FindIndex(c => Vector2.DistanceSquared(c.GridPos, pt) < 4f);
                if (cIdx < 0)
                {
                    cIdx = this.candidates.Count;
                    this.candidates.Add(new BlastCandidate(pt, BuildCoverMask(pt, nodes, rSq)));
                }
                outSteps.Add((cIdx, k));
            }
        }


            if (maxCharges <= 0 || this.candidates.Count == 0) return;
            this.pool.Clear();
            this.curLayer.Clear();
            int seedIdx = 0;
            this.pool.Add(new BeamNode { ParentIdx = -1, CandIdx = -1, Step = 0, PlanPos = -1 });
            int fixedCount = Math.Min(placed.Count, maxCharges);
            for (int p = 0; p < fixedCount; p++)
            {
                var pPos = placed[p];
                var pMask = BuildCoverMask(pPos, nodes, rSq);
                int candIdx = this.candidates.Count;
                this.candidates.Add(new BlastCandidate(pPos, pMask));
                var prev = this.pool[seedIdx];
                ulong fresh = pMask & ~prev.UsedMask;
                EvalStep(fresh, nodes, prev.CollectedRunesMask, prev.CarryWeight, maxCharges - (p + 1), maxCharges, cfg, runeWeights ?? Array.Empty<float>(), out var g, out var ac, out var nextRunes);
                int nextIdx = this.pool.Count;
                this.pool.Add(new BeamNode
                {
                    CollectedRunesMask = nextRunes,
                    ParentIdx = seedIdx,
                    CandIdx = candIdx,
                    PlanPos = -1,
                    Step = p + 1,
                    UsedMask = prev.UsedMask | fresh,
                    CarryWeight = prev.CarryWeight + ac,
                    Score = prev.Score + g,
                });
                seedIdx = nextIdx;
            }
            this.curLayer.Add(seedIdx);
            float lSq = placeRange * placeRange;
            int beam = beamOverride > 0 ? Math.Clamp(beamOverride, 16, 512) : Math.Clamp(cfg.BeamWidth, 16, 256), bestIdx = seedIdx;
            var expandedFans = new HashSet<(int CandIdx, int NodeIdx)>();

            for (int step = fixedCount + 1; step <= maxCharges && this.curLayer.Count > 0; step++)
            {
                this.nextLayer.Clear();
                foreach (var pIdx in this.curLayer)
                {
                    var parent = this.pool[pIdx];
                    var from = parent.CandIdx < 0 ? detonator : this.candidates[parent.CandIdx].GridPos;
                    for (int n = 0; n < nodes.Count; n++)
                    {
                        if ((stepSource & StepSource.Fan) != 0 && (parent.UsedMask & (1UL << n)) == 0 && (nodes[n].ValueScore > 0f || nodes[n].CarryRuneWeight > 0f) && expandedFans.Add((parent.CandIdx, n)))
                            AddFanSteps(from, nodes[n].GridPos);
                    }

                    var planSteps = new List<(int CandIdx, int NextPlanPos)>();
                    AddPlanSteps(from, parent.UsedMask, parent.PlanPos, planSteps);
                    for (int ps = 0; ps < planSteps.Count; ps++)
                    {
                        int pc = planSteps[ps].CandIdx;
                        ulong pFresh = this.candidates[pc].CoverMask & ~parent.UsedMask;
                        EvalStep(pFresh, nodes, parent.CollectedRunesMask, parent.CarryWeight, maxCharges - step, maxCharges, cfg, runeWeights ?? Array.Empty<float>(), out var pg, out var pac, out var pNextRunes);
                        int pNewIdx = this.pool.Count;
                        this.pool.Add(new BeamNode
                        {
                            ParentIdx = pIdx,
                            CandIdx = pc,
                            PlanPos = planSteps[ps].NextPlanPos,
                            Step = step,
                            UsedMask = parent.UsedMask | pFresh,
                            CollectedRunesMask = pNextRunes,
                            CarryWeight = parent.CarryWeight + pac,
                            Score = parent.Score + pg,
                        });
                        this.nextLayer.Add(pNewIdx);
                    }
                    if ((stepSource & StepSource.Fan) == 0) continue;
                    for (int c = 0; c < this.candidates.Count; c++)
                    {
                        if (Vector2.DistanceSquared(from, this.candidates[c].GridPos) > lSq) continue;
                        if (!this.CheckLine(from, this.candidates[c].GridPos, grid, bpr, cfg.MaxBlockedLineCells)) continue;
                        ulong fresh = this.candidates[c].CoverMask & ~parent.UsedMask;
                        EvalStep(fresh, nodes, parent.CollectedRunesMask, parent.CarryWeight, maxCharges - step, maxCharges, cfg, runeWeights ?? Array.Empty<float>(), out var g, out var ac, out var nextRunes);
                        int newIdx = this.pool.Count;
                        this.pool.Add(new BeamNode
                        {
                            ParentIdx = pIdx,
                            CandIdx = c,
                            PlanPos = parent.PlanPos,
                            Step = step,
                            UsedMask = parent.UsedMask | fresh,
                            CollectedRunesMask = nextRunes,
                            CarryWeight = parent.CarryWeight + ac,
                            Score = parent.Score + g,
                        });
                        this.nextLayer.Add(newIdx);
                    }

                }
                if (this.nextLayer.Count == 0) break;
                float Rank(int idx)
                {
                    var bn = this.pool[idx];
                    var pos = this.candidates[bn.CandIdx].GridPos;
                    int rem = maxCharges - bn.Step;
                    float maxReach = (rem * placeRange) + blastRadius;
                    float pot = 0f;
                    for (int n = 0; n < nodes.Count; n++)
                    {
                        if ((bn.UsedMask & (1UL << n)) != 0) continue;
                        var node = nodes[n];
                        float val = node.PlanScore >= 0f ? node.PlanScore : node.ValueScore;
                        if (cfg.PlannerMode == 2)
                        {
                            float nodeVal = cfg.IncludeRewardTiers && node.PlanScore >= 0f ? node.PlanScore : 0f;
                            ulong nb = node.CarryRunesMask & ~bn.CollectedRunesMask;
                            float nw = 0f;
                            var rwArr = runeWeights ?? Array.Empty<float>();
                            for (int b = 0; nb != 0 && b < 64; b++)
                                if ((nb & (1UL << b)) != 0)
                                {
                                    float rw = b < rwArr.Count ? rwArr[b] : 0f;
                                    nw += cfg.Mode2Strategy == 1 ? (rw > 0f ? 1f : 0f) : rw;
                                }
                            float rerollBonus = cfg.ConsiderRerolls && node.CanReroll
                                ? MathF.Max(0f, cfg.RerollExpectedValue - nw) * (rem / (float)Math.Max(1, maxCharges))
                                : 0f;
                            int nodeWaves = (cfg.Mode2Strategy == 1 && cfg.IgnoreWavesInUniqueMode) ? 1 : Math.Max(1, node.Sockets - 1);
                            val = nodeVal + (nw * nodeWaves) + rerollBonus;
                        }
                        if (val <= 0f) continue;
                        float d = Vector2.Distance(pos, node.GridPos);
                        if (d <= maxReach) pot += val / (1f + (d / placeRange));
                    }
                    return bn.Score + pot;
                }
                var ids = this.nextLayer.ToArray();
                var keys = new float[ids.Length];
                for (int i = 0; i < ids.Length; i++)
                    keys[i] = -Rank(ids[i]);
                Array.Sort(keys, ids);
                var seenStates = new HashSet<(ulong Used, int Gx, int Gy)>();
                this.curLayer.Clear();
                for (int i = 0; i < ids.Length && this.curLayer.Count < beam; i++)
                {
                    var bn = this.pool[ids[i]];
                    var p = this.candidates[bn.CandIdx].GridPos;
                    var key = stepSource == StepSource.Plan
                        ? (bn.UsedMask, bn.PlanPos, 0)
                        : (bn.UsedMask, (int)p.X >> 2, (int)p.Y >> 2);
                    if (seenStates.Add(key))
                        this.curLayer.Add(ids[i]);
                }
            }
            float tolSq = cfg.SnapTolerance * cfg.SnapTolerance;
            float bestNet = float.NegativeInfinity;
            int bestDiv = 0;
            for (int i = 1; i < this.pool.Count; i++)
            {
                int div = this.DivergeCount(i, placed, tolSq);
                float net = this.pool[i].Score - (cfg.FullRebuildNoPenalty ? 0f : cfg.ChangePenalty * div);
                if (net > bestNet) { bestNet = net; bestIdx = i; bestDiv = div; }
            }
            this.LastNetScore = bestIdx > 0 ? bestNet : 0f;
            this.LastDiverge = bestDiv;
            for (int idx = bestIdx; idx > 0; idx = this.pool[idx].ParentIdx)
                this.activePath.Add(this.candidates[this.pool[idx].CandIdx].GridPos);
            this.activePath.Reverse();
            for (int i = fixedCount; i + 1 < this.activePath.Count;)
            {
                var prev = i == 0 ? detonator : this.activePath[i - 1];
                if (Vector2.DistanceSquared(prev, this.activePath[i + 1]) > lSq || !this.CheckLine(prev, this.activePath[i + 1], grid, bpr, cfg.MaxBlockedLineCells)) { i++; continue; }
                ulong others = 0;
                for (int j = 0; j < this.activePath.Count; j++)
                    if (j != i) others |= BuildCoverMask(this.activePath[j], nodes, rSq);
                if ((BuildCoverMask(this.activePath[i], nodes, rSq) & ~others) == 0)
                    this.activePath.RemoveAt(i);
                else
                    i++;
            }
            this.LastSolveMs = sw.Elapsed.TotalMilliseconds;
        }

    }
}
