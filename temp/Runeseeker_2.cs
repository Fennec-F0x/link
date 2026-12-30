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
                        for (int b = 0; nb != 0 && b < 64; b++)
                            if ((nb & (1UL << b)) != 0 && b < this.catalog.RuneWeightsByIndex.Length)
                                fw += this.catalog.RuneWeightsByIndex[b];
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
                                bool hasValidRecipe = false;
                                foreach (var r in this.catalog.Recipes)
                                    if (r.RuneIndices.Length >= 3 && r.RewardCount == qty &&
                                        (areaLevel <= 0 || (areaLevel >= r.MinLevel && areaLevel <= r.MaxLevel)) &&
                                        string.Equals(r.RewardName, reward, StringComparison.OrdinalIgnoreCase))
                                    { hasValidRecipe = true; break; }
                                if (!hasValidRecipe) { foreach (var c in kids) q.Enqueue(c); continue; }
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
            var dl = ImGui.GetBackgroundDrawList();
            double minChaos = this.GetMinThresholdChaos();
            float clipTop = 0f, clipBottom = float.MaxValue;
            if (this.panelWinAddr != IntPtr.Zero &&
                GameHelper.Plugin.PluginUiElementReflection.TryGetAbsoluteRect(this.panelWinAddr, out var wPos, out var wSize) &&
                wSize.Y > 0f)
            {
                clipTop = wPos.Y + wSize.Y + 4f;
                clipBottom = ImGui.GetIO().DisplaySize.Y - 40f;
            }
            foreach (var row in this.panelRows)
            {
                if (!GameHelper.Plugin.PluginUiElementReflection.TryGetAbsoluteRect(row.Addr, out var pos, out var size)) continue;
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
                    if (!this.prices.TryGetChaosPrice(r.RewardName, out var unitC)) continue;
                    double c = unitC * r.RewardCount;
                    if (c < minChaos) continue;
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





        public override void DrawSettings()
        {
            if (ImGui.CollapsingHeader($"Profiles (Rules v1) — {this.Settings.ActiveProfile}"))
            {
                void ApplyPreset(string name, int[] v)
                {
                    this.Settings.ActiveProfile = name;
                    this.Settings.PlannerMode = v[0];
                    this.Settings.Mode2Strategy = v[1];
                    this.Settings.IncludeRewardTiers = v[2] != 0;
                    this.Settings.FullRebuildNoPenalty = v[3] != 0;
                    this.Settings.IgnoreWavesInUniqueMode = v[4] != 0;
                    this.Settings.ConsiderRerolls = v[5] != 0;
                    this.Settings.MinFinalSockets = v[6];
                    this.SaveSettings();
                }
                if (ImGui.SmallButton("Value (Mode 1)")) ApplyPreset("Value (Mode 1)", new[] { 1, 0, 1, 0, 0, 0, 0 });
                ImGui.SameLine();
                if (ImGui.SmallButton("M2: Max value")) ApplyPreset("M2: Max value", new[] { 2, 0, 1, 0, 0, 1, 0 });
                ImGui.SameLine();
                if (ImGui.SmallButton("M2: Max unique")) ApplyPreset("M2: Max unique", new[] { 2, 1, 0, 1, 1, 1, 0 });
                ImGui.TextWrapped(this.Settings.PlannerMode == 1
                    ? "Mode 1: maximizes recipe reward value only."
                    : (this.Settings.Mode2Strategy == 0
                        ? "Mode 2 (Max value): unique rune weights * (Sockets - 1) waves + reward tiers."
                        : "Mode 2 (Max unique): counts distinct runes (weight > 0); waves optional."));
                ImGui.InputText("Profile name", ref this.Settings.ActiveProfile, 48);
                ImGui.SameLine();
                if (ImGui.SmallButton("Save") && !string.IsNullOrWhiteSpace(this.Settings.ActiveProfile))
                {
                    this.Settings.SavedProfiles[this.Settings.ActiveProfile.Trim()] = new[]
                    {
                        this.Settings.PlannerMode, this.Settings.Mode2Strategy,
                        this.Settings.IncludeRewardTiers ? 1 : 0, this.Settings.FullRebuildNoPenalty ? 1 : 0,
                        this.Settings.IgnoreWavesInUniqueMode ? 1 : 0, this.Settings.ConsiderRerolls ? 1 : 0,
                        this.Settings.MinFinalSockets,
                    };
                    this.SaveSettings();
                }
                foreach (var (pName, pVals) in this.Settings.SavedProfiles)
                {
                    if (pVals.Length < 7) continue;
                    if (ImGui.SmallButton($"Load {pName}##lp_{pName}")) { ApplyPreset(pName, pVals); break; }
                    ImGui.SameLine();
                    if (ImGui.SmallButton($"X##dp_{pName}")) { this.Settings.SavedProfiles.Remove(pName); this.SaveSettings(); break; }
                }
                void DrawProfilePicker(string label, ref string current)
                {
                    string preview = string.IsNullOrEmpty(current) ? "(none)" : current;
                    if (ImGui.BeginCombo(label, preview))
                    {
                        if (ImGui.Selectable("(none)", string.IsNullOrEmpty(current))) { current = string.Empty; this.SaveSettings(); }
                        foreach (var name in this.Settings.SavedProfiles.Keys)
                            if (ImGui.Selectable(name, current == name)) { current = name; this.SaveSettings(); }
                        ImGui.EndCombo();
                    }
                }
                DrawProfilePicker("Auto profile: Map", ref this.Settings.MapProfileName);
                DrawProfilePicker("Auto profile: Logbook", ref this.Settings.LogbookProfileName);

            }


            if (ImGui.SliderInt("Planner mode (1=Value, 2=Runes)", ref this.Settings.PlannerMode, 1, 2))
                this.SaveSettings();

            bool considerRerolls = this.Settings.ConsiderRerolls;
            if (ImGui.Checkbox("Consider rerolls", ref considerRerolls))
            {
                this.Settings.ConsiderRerolls = considerRerolls;
                this.SaveSettings();
            }

            if (ImGui.Checkbox("Show summary window", ref this.Settings.ShowSummaryWindow))
                this.SaveSettings();

            if (this.Settings.PlannerMode == 2)
            {
                string[] strats = { "Max value", "Max unique runes" };
                if (ImGui.Combo("Mode 2 strategy", ref this.Settings.Mode2Strategy, strats, strats.Length))
                    this.SaveSettings();
                if (ImGui.Checkbox("Include reward tiers", ref this.Settings.IncludeRewardTiers))
                    this.SaveSettings();
                if (ImGui.Checkbox("Full rebuild (no change penalty)", ref this.Settings.FullRebuildNoPenalty))
                    this.SaveSettings();
                if (this.Settings.Mode2Strategy == 1 && ImGui.Checkbox("Ignore waves in unique mode", ref this.Settings.IgnoreWavesInUniqueMode))
                    this.SaveSettings();
                if (ImGui.InputFloat("Reroll threshold", ref this.Settings.RerollExpectedValue, 0f, 0f, "%.2f"))
                    this.SaveSettings();
                float avgPos = 0f;
                int posCnt = 0;
                foreach (var rw in this.catalog.RuneWeightsByIndex)
                    if (rw > 0f) { avgPos += rw; posCnt++; }
                if (posCnt > 0) avgPos /= posCnt;
                ImGui.SameLine();
                if (ImGui.SmallButton($"Use avg ({avgPos:F2})"))
                {
                    this.Settings.RerollExpectedValue = avgPos;
                    this.SaveSettings();
                }
                if (ImGui.InputInt("Min final sockets (0=off)", ref this.Settings.MinFinalSockets))
                {
                    this.Settings.MinFinalSockets = Math.Clamp(this.Settings.MinFinalSockets, 0, 16);
                    this.SaveSettings();
                }
            }

            if (ImGui.Combo("Display currency", ref this.Settings.DisplayCurrency, CurrencyLabels, CurrencyLabels.Length))
            {
                this.SaveSettings();
            }
            float minVal = this.Settings.DisplayCurrency == 0 ? 0.1f : 1f;
            string fmt = this.Settings.DisplayCurrency == 0 ? "%.2f" : (this.Settings.DisplayCurrency == 1 ? "%.1f" : "%.0f");
            if (ImGui.InputFloat("Min reward", ref this.Settings.MinRewardPriceChaos, 0f, 0f, fmt))
            {
                this.Settings.MinRewardPriceChaos = Math.Clamp(this.Settings.MinRewardPriceChaos, minVal, 50f);
                this.SaveSettings();
            }

            if (ImGui.CollapsingHeader("Advanced / Technical"))
            {
                if (ImGui.InputInt("Max blocked line cells (0=strict)", ref this.Settings.MaxBlockedLineCells))
                {
                    this.Settings.MaxBlockedLineCells = Math.Clamp(this.Settings.MaxBlockedLineCells, 0, 20);
                    this.SaveSettings();
                }

                if (ImGui.InputInt("Beam width (16..256)", ref this.Settings.BeamWidth))
                {
                    this.Settings.BeamWidth = Math.Clamp(this.Settings.BeamWidth, 16, 256);
                    this.SaveSettings();
                }

                if (ImGui.Button("Test deep solve (512 / fan 8)") && this.hasDetonator && this.nodes.Count > 0 && this.lastGrid.Length > 0)
                {
                    float normScore = this.planner.LastNetScore;
                    double normMs = this.planner.LastSolveMs;
                    this.planner.Solve(this.detonatorPos, this.nodes, this.placedCoords, this.lastMaxK, this.lastRangeL, this.lastRadiusR, this.lastGrid, this.lastBpr, this.Settings, this.lastDupRunic, this.catalog.RuneWeightsByIndex, null, StepSource.Fan, 512, 8);
                    this.deepCompareText = $"Normal: {normScore:F1} ({normMs:F1} ms) | Deep: {this.planner.LastNetScore:F1} ({this.planner.LastSolveMs:F1} ms)";
                }
                ImGui.Text(this.deepCompareText);


                string[] replanModes = { "Plan + Fan (auto)", "Plan only", "Fan only (legacy)" };
                if (ImGui.Combo("Replan mode", ref this.Settings.ReplanMode, replanModes, replanModes.Length))
                    this.SaveSettings();

                if (ImGui.Checkbox("Show safe click zone", ref this.Settings.ShowSafeClickZone))
                    this.SaveSettings();

                if (ImGui.InputFloat("Rollback trigger rune weight", ref this.Settings.RollbackTriggerRuneWeight)) this.SaveSettings();
                if (ImGui.InputFloat("Rollback min gain %", ref this.Settings.RollbackMinGainPercent)) this.SaveSettings();
                if (ImGui.InputFloat("Rollback min gain score", ref this.Settings.RollbackMinGainScore)) this.SaveSettings();
                if (ImGui.Checkbox("Rollback alert sound (rollback.wav)", ref this.Settings.RollbackAlertSound)) this.SaveSettings();



                if (ImGui.InputFloat("Change penalty", ref this.Settings.ChangePenalty)) this.SaveSettings();
                if (ImGui.InputFloat("Snap tolerance", ref this.Settings.SnapTolerance)) this.SaveSettings();
                if (ImGui.InputInt("Radius statId", ref this.Settings.RadiusStatId)) this.SaveSettings();
                if (ImGui.InputInt("Placement statId", ref this.Settings.PlacementRangeStatId)) this.SaveSettings();
                if (ImGui.InputInt("Charges statId", ref this.Settings.ChargesStatId)) this.SaveSettings();
                if (ImGui.InputInt("Duplicated runic statId", ref this.Settings.DuplicatedRunicMonstersStatId)) this.SaveSettings();
            }

            if (ImGui.CollapsingHeader("Rune weights (Mode 2)"))
            {
                for (int cat = 0; cat < 2; cat++)
                {
                    string catTitle = cat == 0 ? "Base runes (0..22)" : "Rare runes (23+)";
                    if (!ImGui.TreeNode(catTitle)) continue;
                    foreach (var (idx, name) in this.catalog.RuneNames)
                    {
                        bool isRare = idx >= 23;
                        if ((cat == 1) != isRare) continue;
                        float w = idx < this.catalog.RuneWeightsByIndex.Length
                            ? this.catalog.RuneWeightsByIndex[idx]
                            : 0f;
                        ImGui.SetNextItemWidth(90f);
                        if (ImGui.InputFloat($"{name}##rw_{idx}", ref w, 0f, 0f, "%.2f"))
                        {
                            this.Settings.RuneWeightsByName[name] = w;
                            this.SaveSettings();
                        }
                    }
                    ImGui.TreePop();
                }
            }

            if (ImGui.CollapsingHeader("Reward tiers (Mode 2)"))
            {
                for (int i = 0; i < this.Settings.RewardTiers.Count; i++)
                {
                    var tier = this.Settings.RewardTiers[i];
                    float minC = tier.MinChaos, weight = tier.Weight;
                    ImGui.SetNextItemWidth(90f);
                    bool ch = ImGui.InputFloat($"Min value##tc_{i}", ref minC, 0f, 0f, "%.1f");
                    ImGui.SameLine();
                    ImGui.SetNextItemWidth(90f);
                    ch |= ImGui.InputFloat($"Weight##tw_{i}", ref weight, 0f, 0f, "%.2f");
                    if (ch) { tier.MinChaos = minC; tier.Weight = weight; this.SaveSettings(); }
                    ImGui.SameLine();
                    if (ImGui.SmallButton($"X##td_{i}"))
                    {
                        this.Settings.RewardTiers.RemoveAt(i);
                        this.SaveSettings();
                        break;
                    }
                }
                if (ImGui.SmallButton("Add tier"))
                {
                    this.Settings.RewardTiers.Add(new RewardTierRule { MinChaos = 100f, Weight = 1f });
                    this.SaveSettings();
                }
            }


            /*
            if (ImGui.CollapsingHeader("Diagnostics"))
            {
                ImGui.Text($"Detonator: {this.hasDetonator} | Nodes: {this.nodes.Count} | Placed: {this.placedCoords.Count}");
                float minDetDist = float.MaxValue;
                foreach (var n in this.nodes)
                    minDetDist = MathF.Min(minDetDist, Vector2.Distance(this.detonatorPos, n.GridPos));
                ImGui.Text($"MinDetDist={minDetDist:F1} | ActivePath={this.planner.ActivePath.Count}");
                float maxStep = 0f;
                int blockedSteps = 0;
                var walkArea = Core.States.InGameStateObject.CurrentAreaInstance;
                var wGrid = walkArea.GridWalkableData;
                int wBpr = walkArea.TerrainMetadata.BytesPerRow;
                for (int i = 0; i < this.planner.ActivePath.Count; i++)
                {
                    var p = this.planner.ActivePath[i];
                    var prevP = i == 0 ? this.detonatorPos : this.planner.ActivePath[i - 1];
                    maxStep = MathF.Max(maxStep, Vector2.Distance(prevP, p));
                    int gx = (int)p.X, gy = (int)p.Y;
                    int byteIdx = (gy * wBpr) + (gx >> 1);
                    if (gx < 0 || gy < 0 || wBpr <= 0 || (uint)byteIdx >= (uint)wGrid.Length)
                    {
                        blockedSteps++;
                    }
                    else
                    {
                        int nibble = (gx & 1) == 0 ? (wGrid[byteIdx] & 0xF) : (wGrid[byteIdx] >> 4);
                        if (nibble == 0) blockedSteps++;
                    }
                }
                ImGui.Text($"MaxStep={maxStep:F1} | Blocked={blockedSteps}");
                if (ImGui.SmallButton("Save snapshot"))
                {
                    var sb = new System.Text.StringBuilder();
                    var snapArea = Core.States.InGameStateObject.CurrentAreaInstance;
                    sb.AppendLine($"=== {DateTime.Now:yyyy-MM-dd HH:mm:ss} hash={snapArea.AreaHash} det={this.detonatorPos} ===");
                    for (int i = 0; i < this.placedCoords.Count; i++)
                    {
                        var prev = i == 0 ? this.detonatorPos : this.placedCoords[i - 1];
                        sb.AppendLine($"P{i + 1}={this.placedCoords[i]} step={Vector2.Distance(prev, this.placedCoords[i]):F2}");
                    }
                    foreach (var n in this.nodes)
                    {
                        float d1 = this.placedCoords.Count > 0 ? Vector2.Distance(this.placedCoords[^1], n.GridPos) : -1f;
                        sb.AppendLine($"rem #{n.EntityId} pos={n.GridPos} s={n.Sockets} anc={n.AnchorRuneIdx} dLast={d1:F2}");
                    }
                    foreach (var p in ReadMapMods(snapArea))
                    {
                        var (id, val) = ReadStatPair(p);
                        if (val != 0) sb.AppendLine($"mapMod {id}={val}");
                    }
                    foreach (var p in snapArea.ReadAreaStats())
                    {
                        var (id, val) = ReadStatPair(p);
                        if (val != 0) sb.AppendLine($"areaStat {id}={val}");
                    }
                    File.AppendAllText(Path.Join(this.DllDirectory, "snapshots.log"), sb.ToString());
                }


                ImGui.Text($"Recipes: {this.catalog.Recipes.Count} | Runes: {this.catalog.RuneNames.Count} | DetPos: {this.detonatorPos}");

                var chkArea = Core.States.InGameStateObject.CurrentAreaInstance;
                var chkMods = ReadMapMods(chkArea);
                bool hasRad = false, hasRng = false, hasChg = false, hasDup = false;
                foreach (var p in chkArea.ReadAreaStats())
                {
                    var (sid, sval) = ReadStatPair(p);
                    if (sval == 0) continue;
                    if (sid == this.Settings.RadiusStatId) hasRad = true;
                    else if (sid == this.Settings.PlacementRangeStatId) hasRng = true;
                    else if (sid == this.Settings.ChargesStatId) hasChg = true;
                    else if (sid == this.Settings.DuplicatedRunicMonstersStatId) hasDup = true;
                }
                ImGui.Text($"PostPatch | MapMods={chkMods.Length} | hit R={hasRad} L={hasRng} K={hasChg} Dup={hasDup}");

                double dbgDiv = 0;
                bool hasDiv = this.prices != null && this.prices.TryGetChaosPrice("Divine Orb", out dbgDiv);
                int dbgMatch = 0, dbgPriced = 0;
                if (this.nodes.Count > 0)
                {
                    var n0 = this.nodes[0];
                    foreach (var r in this.catalog.Recipes)
                    {
                        if (!RecipeCatalog.Matches(r, chkArea.CurrentAreaLevel, n0.Sockets, n0.AnchorRuneIdx)) continue;
                        dbgMatch++;
                        if (this.prices != null && this.prices.TryGetChaosPrice(r.RewardName, out var c) && c >= this.GetMinThresholdChaos())
                            dbgPriced++;
                    }
                }
                int byLvl = 0, bySock = 0, byAnc = 0;
                if (this.nodes.Count > 0)
                {
                    var n0 = this.nodes[0];
                    foreach (var r in this.catalog.Recipes)
                    {
                        if (r.MinLevel <= chkArea.CurrentAreaLevel && chkArea.CurrentAreaLevel <= r.MaxLevel) byLvl++;
                        if (r.RuneIndices.Length == n0.Sockets) bySock++;
                        if (Array.IndexOf(r.RuneIndices, n0.AnchorRuneIdx) >= 0) byAnc++;
                    }
                }
                ImGui.Text($"MatchDbg | lvl={chkArea.CurrentAreaLevel} byLvl={byLvl} bySock={bySock} byAnc={byAnc} match={dbgMatch}");


                foreach (var (k, ent) in Core.States.InGameStateObject.CurrentAreaInstance.AwakeEntities)
                {
                    if (ent.Path != RemnantPath) continue;
                    bool ok = this.socketReader.TryRead(ent, out var st);
                    string lockInfo = st.LockedRuneNames is { Length: > 0 } ? $" [{string.Join(", ", st.LockedRuneNames)}]" : string.Empty;
                    ImGui.Text($"rem #{k.id} ok={ok} s={st.Sockets} ancSlot={st.AnchorSlot} ancRune={st.AnchorRuneIdx} mask=0x{st.CarrySlotsMask:X} act={st.ActivatedState} lock=0x{st.LockedRecipePtr:X}{lockInfo} fb={st.UsedFallback}");
                }
                foreach (var node in this.nodes)
                    ImGui.Text($"#{node.EntityId} val={node.ValueScore:F1} carry={node.CarryRuneWeight:F1} reroll={node.CanReroll}");

                var curArea = Core.States.InGameStateObject.CurrentAreaInstance;
                var mapModIds = new HashSet<int>();
                foreach (var mp in ReadMapMods(curArea))
                {
                    var (mId, mVal) = ReadStatPair(mp);
                    if (mVal != 0) mapModIds.Add(mId);
                }
                foreach (var pair in curArea.ReadAreaStats())
                {
                    var (statId, statVal) = ReadStatPair(pair);
                    if (statVal != 0 && (mapModIds.Count == 0 || mapModIds.Contains(statId)))
                        ImGui.Text($"modStat {statId} = {statVal}");
                }
                foreach (var (k, ent) in curArea.AwakeEntities)
                {
                    if (ent.Path != DetonatorPath) continue;
                    ImGui.Text($"det #{k.id}");
                    if (ent.TryGetComponent<StateMachine>(out var dsm) && dsm.States != null)
                        foreach (var s in dsm.States)
                            ImGui.Text($"  detState {s.Name} = {s.Value}");
                }
            
            }
            */
        }

        private static (int Id, int Value) ReadStatPair<T>(T stat) where T : unmanaged
        {
            var ints = MemoryMarshal.Cast<T, int>(MemoryMarshal.CreateReadOnlySpan(ref stat, 1));
            return ints.Length >= 2 ? (ints[0], ints[1]) : (0, 0);
        }

        private static GameOffsets.Objects.Components.StatArrayStruct[] ReadMapMods(AreaInstance area)
        {
            try
            {
                var h = Core.Process.GetType().GetProperty("Handle",
                    System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Public)?.GetValue(Core.Process);
                if (h == null || area.Address == IntPtr.Zero) return [];
                var flags = System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic;
                var rm = h.GetType().GetMethod("ReadMemory", flags, new[] { typeof(IntPtr) })
                    ?.MakeGenericMethod(typeof(GameOffsets.Natives.StdVector));
                var rv = h.GetType().GetMethod("ReadStdVector", flags, new[] { typeof(GameOffsets.Natives.StdVector) })
                    ?.MakeGenericMethod(typeof(GameOffsets.Objects.Components.StatArrayStruct));
                if (rm == null || rv == null) return [];
                var vec = (GameOffsets.Natives.StdVector)rm.Invoke(
                    h, new object[] { area.Address + GameOffsets.Objects.States.InGameState.AreaInstanceOffsets.MapModsOffset })!;
                if (vec.First == IntPtr.Zero || vec.Last > vec.End || vec.TotalElements(2 * sizeof(int)) is <= 0 or > 4096)
                    return [];
                return (GameOffsets.Objects.Components.StatArrayStruct[]?)rv.Invoke(h, new object[] { vec }) ?? [];
            }
            catch { return []; }
        }




        private void ComputeAreaParams(
            AreaInstance area, out int maxK, out float rangeL, out float radiusR, out bool dupRunic)
        {
            float radPct = 0f, rangePct = 0f, chargesPct = 0f;
            dupRunic = false;
            var modIds = new HashSet<int>();
            foreach (var mp in ReadMapMods(area))
            {
                var (mId, mVal) = ReadStatPair(mp);
                if (mVal != 0) modIds.Add(mId);
            }
            foreach (var pair in area.ReadAreaStats())
            {
                var (id, val) = ReadStatPair(pair);
                if (id == 0 || (modIds.Count > 0 && !modIds.Contains(id))) continue;
                if (id == this.Settings.RadiusStatId) radPct += val;
                else if (id == this.Settings.PlacementRangeStatId) rangePct += val;
                else if (id == this.Settings.ChargesStatId) chargesPct += val;
                else if (id == this.Settings.DuplicatedRunicMonstersStatId && val > 0) dupRunic = true;
            }
            maxK = Math.Max(1, (int)MathF.Floor(this.Settings.BaseCharges * (1f + chargesPct / 100f)) + this.Settings.ChargesOffset);
            rangeL = MathF.Max(1f, this.Settings.BasePlacementRange * (1f + rangePct / 100f) + this.Settings.PlacementRangeOffset);
            radiusR = MathF.Max(1f, this.Settings.BaseBlastRadius * (1f + radPct / 100f) + this.Settings.RadiusOffset);
        }
    }
}
