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
        string[]? LockedRuneNames = null);


    public readonly record struct BlastCandidate(Vector2 GridPos, ulong CoverMask);

    public sealed class ChainPlanner
    {
        private readonly List<BlastCandidate> candidates = new(256);
        private readonly List<Vector2> activePath = new(16);
        private readonly HashSet<long> closedDoors = new();
        private bool doorsBuilt;
        public IReadOnlyList<Vector2> ActivePath => this.activePath;
        public void Clear()
        {
            this.candidates.Clear();
            this.activePath.Clear();
            this.closedDoors.Clear();
            this.doorsBuilt = false;
        }

        public void SetClosedDoors(IEnumerable<(int X, int Y)> doors)
        {
            if (this.doorsBuilt) return;
            this.closedDoors.Clear();
            foreach (var (x, y) in doors)
                this.closedDoors.Add(((long)x << 32) | (uint)y);
            this.doorsBuilt = true;
        }

        private bool IsWalkable(int x, int y, byte[] grid, int bytesPerRow)
        {
            if (x < 0 || y < 0 || bytesPerRow <= 0) return false;
            var byteIdx = y * bytesPerRow + (x >> 1);
            if (byteIdx >= grid.Length) return false;
            var cell = (x & 1) == 0 ? grid[byteIdx] & 0x0F : grid[byteIdx] >> 4;
            return cell > 0 && !this.closedDoors.Contains(((long)x << 32) | (uint)y);
        }
        private bool CheckLine(Vector2 a, Vector2 b, byte[] grid, int bytesPerRow)
        {
            int x0 = (int)MathF.Round(a.X), y0 = (int)MathF.Round(a.Y);
            int x1 = (int)MathF.Round(b.X), y1 = (int)MathF.Round(b.Y);
            int dx = Math.Abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
            int dy = -Math.Abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
            int err = dx + dy, steps = Math.Max(dx, -dy), cur = 0;
            while (true)
            {
                if (cur > 2 && cur < steps - 2 && !this.IsWalkable(x0, y0, grid, bytesPerRow)) return false;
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
            bool found = this.IsWalkable(cx, cy, grid, bpr);
            for (int r = 1; !found && r <= 4; r++)
            {
                for (int dy = -r; !found && dy <= r; dy++)
                    for (int dx = -r; !found && dx <= r; dx++)
                        if (this.IsWalkable(cx + dx, cy + dy, grid, bpr))
                        { best = new Vector2(cx + dx, cy + dy); found = true; }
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
            public int Step;
            public ulong UsedMask;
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
            ulong freshMask,
            IReadOnlyList<ExpeditionNode> nodes,
            float carryBefore,
            RuneseekerSettings cfg,
            bool duplicatedRunic,
            out float gain,
            out float addedCarry)
        {
            gain = 0f;
            addedCarry = 0f;
            float runicMul = duplicatedRunic ? cfg.DuplicatedRunicMultiplier : 1f;
            for (int i = 0; freshMask != 0 && i < nodes.Count; i++)
            {
                if ((freshMask & (1UL << i)) == 0) continue;
                var node = nodes[i];
                gain += node.ValueScore;
                if (cfg.PlannerMode == 2)
                {
                    gain += carryBefore * runicMul;
                    gain += node.CarryRuneWeight * cfg.EarlyStepMultiplier;
                    if (node.CanReroll) gain += cfg.RerollExpectedValue;
                    addedCarry += node.CarryRuneWeight;
                }
            }
        }
        public void Solve(
            Vector2 detonator, IReadOnlyList<ExpeditionNode> nodes, IReadOnlyList<Vector2> placed,
            int maxCharges, float placeRange, float blastRadius, byte[] grid, int bpr,
            RuneseekerSettings cfg, bool duplicatedRunic)
        {
            this.activePath.Clear();
            this.BuildCandidates(nodes, blastRadius, grid, bpr);
            float rSq = blastRadius * blastRadius;
            float stepLen = placeRange * 0.96f;
            void AddFanSteps(Vector2 origin, Vector2 target)
            {
                var diff = target - origin;
                float dist = diff.Length();
                if (dist <= placeRange) return;
                float baseAng = MathF.Atan2(diff.Y, diff.X);
                int added = 0;
                for (int k = 0; k <= 6 && added < 2; k++)
                {
                    float off = k * 0.26f;
                    for (int s = 0; s < (k == 0 ? 1 : 2) && added < 2; s++)
                    {
                        float ang = baseAng + (s == 0 ? off : -off);
                        var pt = origin + (new Vector2(MathF.Cos(ang), MathF.Sin(ang)) * stepLen);
                        if (!this.IsWalkable((int)MathF.Round(pt.X), (int)MathF.Round(pt.Y), grid, bpr)) continue;
                        bool dup = false;
                        for (int e = 0; e < this.candidates.Count; e++)
                            if (Vector2.DistanceSquared(this.candidates[e].GridPos, pt) < 324f) { dup = true; break; }
                        if (!dup) { this.candidates.Add(new BlastCandidate(pt, BuildCoverMask(pt, nodes, rSq))); added++; }
                    }
                }
            }

            if (maxCharges <= 0 || this.candidates.Count == 0) return;
            this.pool.Clear();
            this.curLayer.Clear();
            this.pool.Add(new BeamNode { ParentIdx = -1, CandIdx = -1, Step = 0 });
            this.curLayer.Add(0);
            float lSq = placeRange * placeRange;
            int beam = Math.Clamp(cfg.BeamWidth, 16, 256), bestIdx = 0;
            for (int step = 1; step <= maxCharges && this.curLayer.Count > 0; step++)
            {
                this.nextLayer.Clear();
                foreach (var pIdx in this.curLayer)
                {
                    var parent = this.pool[pIdx];
                    var from = parent.CandIdx < 0 ? detonator : this.candidates[parent.CandIdx].GridPos;
                    for (int n = 0; n < nodes.Count; n++)
                    {
                        if ((parent.UsedMask & (1UL << n)) == 0 && (nodes[n].ValueScore > 0f || nodes[n].CarryRuneWeight > 0f))
                            AddFanSteps(from, nodes[n].GridPos);
                    }

                    for (int c = 0; c < this.candidates.Count; c++)
                    {
                        ulong fresh = this.candidates[c].CoverMask & ~parent.UsedMask;
                        bool isBridge = this.candidates[c].CoverMask == 0;
                        if ((!isBridge && fresh == 0) || Vector2.DistanceSquared(from, this.candidates[c].GridPos) > lSq) continue;
                        EvalStep(fresh, nodes, parent.CarryWeight, cfg, duplicatedRunic, out var g, out var ac);
                        this.nextLayer.Add(this.pool.Count);
                        this.pool.Add(new BeamNode { ParentIdx = pIdx, CandIdx = c, Step = step, UsedMask = parent.UsedMask | fresh, CarryWeight = parent.CarryWeight + ac, Score = parent.Score + g });
                    }
                }
                if (this.nextLayer.Count == 0) break;
                float Rank(int idx)
                {
                    var bn = this.pool[idx];
                    var pos = this.candidates[bn.CandIdx].GridPos;
                    float maxReach = ((maxCharges - bn.Step) * placeRange) + blastRadius;
                    float pot = 0f;
                    for (int n = 0; n < nodes.Count; n++)
                    {
                        if ((bn.UsedMask & (1UL << n)) != 0 || nodes[n].ValueScore <= 0f) continue;
                        float d = Vector2.Distance(pos, nodes[n].GridPos);
                        if (d <= maxReach) pot += nodes[n].ValueScore / (1f + d / placeRange);
                    }
                    return bn.Score + pot;
                }
                this.nextLayer.Sort((a, b) => Rank(b).CompareTo(Rank(a)));
                this.curLayer.Clear();
                int keep = Math.Min(beam, this.nextLayer.Count);
                for (int i = 0; i < keep; i++)
                    this.curLayer.Add(this.nextLayer[i]);
            }
            float tolSq = cfg.SnapTolerance * cfg.SnapTolerance;
            float bestNet = float.NegativeInfinity;
            for (int i = 1; i < this.pool.Count; i++)
            {
                float net = this.pool[i].Score - cfg.ChangePenalty * this.DivergeCount(i, placed, tolSq);
                if (net > bestNet) { bestNet = net; bestIdx = i; }
            }
            for (int idx = bestIdx; idx > 0; idx = this.pool[idx].ParentIdx)
                this.activePath.Add(this.candidates[this.pool[idx].CandIdx].GridPos);
            this.activePath.Reverse();
            for (int i = 0; i + 1 < this.activePath.Count;)
            {
                var prev = i == 0 ? detonator : this.activePath[i - 1];
                if (Vector2.DistanceSquared(prev, this.activePath[i + 1]) > lSq) { i++; continue; }
                ulong others = 0;
                for (int j = 0; j < this.activePath.Count; j++)
                    if (j != i) others |= BuildCoverMask(this.activePath[j], nodes, rSq);
                if ((BuildCoverMask(this.activePath[i], nodes, rSq) & ~others) == 0)
                    this.activePath.RemoveAt(i);
                else
                    i++;
            }
        }

    }
}
