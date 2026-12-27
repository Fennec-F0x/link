namespace LootValue
{
    using GameHelper.Plugin;
    using ImGuiNET;
    using Newtonsoft.Json.Linq;
    using System;
    using System.Collections.Generic;
    using System.IO;
    using System.Linq;
    using System.Numerics;
    using System.Text.RegularExpressions;
    using Vortice.Mathematics;

    public sealed class RuneRecipeEntry
    {
        public int Size { get; init; }
        public int[] RuneIndices { get; init; } = Array.Empty<int>();
        public string Reward { get; init; } = string.Empty;
        public int MinLevel { get; init; } = 1;
        public int MaxLevel { get; init; } = 100;
        public int Qty { get; init; } = 1;
        public string RuneSummary { get; init; } = string.Empty;
    }


    public sealed class PricedRuneRow
    {
        public string Reward { get; init; } = string.Empty;
        public int Qty { get; init; } = 1;
        public string RuneSummary { get; init; } = string.Empty;
        public double ChaosTotal { get; init; }
        public bool HasPrice { get; init; }
    }

    public sealed class RuneStoneSection
    {
        public int Index { get; init; }
        public uint EntityId { get; init; }
        public Vector3 WorldPos { get; init; }
        public int Sockets { get; init; }
        public int AnchorSlot { get; init; } = -1;
        public int AnchorRuneIdx { get; init; } = -1;
        public bool Activated { get; init; }
        public List<PricedRuneRow> Rows { get; init; } = new();
    }

    public static class RuneshapeOverlay
    {
        private static readonly List<RuneRecipeEntry> Catalog = new();
        private static readonly HashSet<(int Rune, int Pos, int Size)> ValidAnchors = new();
        private static readonly Regex EnPattern = new(@"^(\d{1,3})x\s+(.+)$", RegexOptions.Compiled);
        private static readonly Regex RuPattern = new(@"^(.+?)\s*\((\d{1,3})\)$", RegexOptions.Compiled);
        private static string minPriceFile = string.Empty;
        private static float lastSavedMinPrice = -1f;

        public static float InitMinPrice(string folder)
        {
            minPriceFile = Path.Join(folder, "runeshape_min_price.txt");
            try
            {
                if (File.Exists(minPriceFile) &&
                    float.TryParse(
                        File.ReadAllText(minPriceFile).Trim(),
                        System.Globalization.NumberStyles.Float,
                        System.Globalization.CultureInfo.InvariantCulture,
                        out var saved))
                {
                    saved = Math.Clamp(saved, 0f, 10000f);
                    lastSavedMinPrice = saved;
                    return saved;
                }
            }
            catch
            {
            }

            lastSavedMinPrice = 0f;
            return 0f;
        }

        public static void SaveMinPriceIfChanged(float value)
        {
            if (string.IsNullOrEmpty(minPriceFile) || Math.Abs(value - lastSavedMinPrice) < 0.0001f)
            {
                return;
            }

            lastSavedMinPrice = value;
            try
            {
                File.WriteAllText(
                    minPriceFile,
                    value.ToString(System.Globalization.CultureInfo.InvariantCulture));
            }
            catch
            {
            }
        }

        private static string FormatCurrencyValue(double val, string cur)
        {
            if (cur.Contains("ex", StringComparison.OrdinalIgnoreCase))
            {
                return $"{Math.Floor(val):0} {cur}";
            }

            if (cur.Contains("chaos", StringComparison.OrdinalIgnoreCase))
            {
                return $"{Math.Floor(val * 10.0) / 10.0:0.#} {cur}";
            }

            if (cur.Contains("div", StringComparison.OrdinalIgnoreCase))
            {
                return $"{Math.Floor(val * 100.0) / 100.0:0.##} {cur}";
            }

            return $"{val} {cur}";
        }
        public static void LoadCatalog(string folder)
        {
            Catalog.Clear();
            try
            {
                var file = Path.Join(folder, "expedition2_recipes.json");
                if (!File.Exists(file)) return;
                var root = JObject.Parse(File.ReadAllText(file));
                if (root["recipes"] is not JArray items) return;

                foreach (var node in items.OfType<JObject>())
                {
                    var rewardObj = node["reward"] as JObject;
                    var reward = rewardObj?.Value<string>("name");

                    if (string.IsNullOrWhiteSpace(reward))
                    {
                        reward = node.Value<string>("description");
                    }

                    if (string.IsNullOrWhiteSpace(reward)) continue;
                    var qty = Math.Max(1, node.Value<int?>("rewardCount") ?? 1);
                    var runesToken = node["runes"] as JArray;
                    var summary = runesToken == null
                        ? string.Empty
                        : string.Join(" + ", runesToken.Select(x => x.ToString()));
                    var size = Math.Max(0, node.Value<int?>("size") ?? (runesToken?.Count ?? 0));
                    var runeIndices = (node["runeIdx"] as JArray)?.Select(x => (int)x).ToArray()
                        ?? Array.Empty<int>();
                    Catalog.Add(new RuneRecipeEntry
                    {
                        Size = size,
                        RuneIndices = runeIndices,
                        Reward = reward.Trim(),
                        MinLevel = node.Value<int?>("minLevel") ?? 1,
                        MaxLevel = node.Value<int?>("maxLevel") ?? 100,
                        Qty = qty,
                        RuneSummary = summary,
                    });
                }
                ValidAnchors.Clear();
                if (root["runeWeights"] is JArray weights)
                {
                    foreach (var w in weights.OfType<JObject>())
                    {
                        var rune = w.Value<int?>("rune") ?? -1;
                        var pos = w.Value<int?>("pos") ?? -1;
                        var size = w.Value<int?>("size") ?? -1;
                        var minLevel = w.Value<int?>("minLevel") ?? 1;
                        if (rune >= 0 && pos >= 1 && size >= 1 && minLevel < 100)
                        {
                            ValidAnchors.Add((rune, pos, size));
                        }
                    }
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine($"[LootValue] Runeshape catalog load failed: {ex.Message}");
            }
        }


        public static bool TryParseLine(string raw, out int qty, out string reward)
        {
            qty = 1;
            reward = string.Empty;
            var text = (raw ?? string.Empty).Trim();
            if (text.Length == 0 ||
                text.StartsWith("[dnt-", StringComparison.Ordinal) ||
                text.StartsWith("Skill:", StringComparison.Ordinal))
            {
                return false;
            }

            var en = EnPattern.Match(text);
            if (en.Success)
            {
                qty = Math.Max(1, int.Parse(en.Groups[1].Value));
                reward = en.Groups[2].Value.Trim();
                return reward.Length > 0;
            }

            var ru = RuPattern.Match(text);
            if (ru.Success)
            {
                reward = ru.Groups[1].Value.Trim();
                qty = Math.Max(1, int.Parse(ru.Groups[2].Value));
                return reward.Length > 0;
            }

            reward = text;
            return true;
        }

        public static List<PricedRuneRow> BuildRankedRows()
        {
            var rows = new List<PricedRuneRow>(Catalog.Count);
            foreach (var entry in Catalog)
            {
                var unit = PoeNinjaPriceFetcher.GetPrice(entry.Reward);
                var hasPrice = unit != null && unit.PriceChaos > 0;
                rows.Add(new PricedRuneRow
                {
                    Reward = entry.Reward,
                    Qty = entry.Qty,
                    RuneSummary = entry.RuneSummary,
                    ChaosTotal = hasPrice ? unit!.PriceChaos * entry.Qty : 0,
                    HasPrice = hasPrice,
                });
            }

            return rows
                .OrderByDescending(r => r.HasPrice)
                .ThenByDescending(r => r.ChaosTotal)
                .ToList();
        }

        public static List<PricedRuneRow> BuildRowsForSockets(
            int sockets,
            int anchorSlot,
            int anchorRuneIdx,
            int areaLevel = 0)
        {
            var matched = new List<PricedRuneRow>();
            bool anchored = anchorSlot >= 0 && anchorRuneIdx >= 0;
            foreach (var item in Catalog)
            {
                bool badSize = item.Size < 3 || (sockets > 0 && item.Size > sockets);
                if (badSize) continue;
                if (areaLevel > 0 && (areaLevel < item.MinLevel || areaLevel > item.MaxLevel)) continue;
                if (anchored && (anchorSlot >= item.RuneIndices.Length || item.RuneIndices[anchorSlot] != anchorRuneIdx)) continue;
                if (anchored && ValidAnchors.Count > 0 && !ValidAnchors.Contains((anchorRuneIdx, anchorSlot + 1, item.Size))) continue;
                var cleanName = item.Reward.Replace('\u2019', '\'');
                var priceInfo = PoeNinjaPriceFetcher.GetPrice(cleanName) ?? PoeNinjaPriceFetcher.GetPrice(item.Reward);
                bool priced = priceInfo != null && priceInfo.PriceChaos > 0;
                matched.Add(new PricedRuneRow { Reward = item.Reward, Qty = item.Qty, RuneSummary = item.RuneSummary, ChaosTotal = priced ? priceInfo!.PriceChaos * item.Qty : 0, HasPrice = priced });
            }
            return matched.OrderByDescending(x => x.HasPrice).ThenByDescending(x => x.ChaosTotal).ToList();
        }




        public static void DrawSummaryWindow(
            IReadOnlyList<PricedRuneRow> rows,
            int displayCurrency,
            ref bool isOpen,
            ref string searchFilter)
        {
            if (!isOpen || rows.Count == 0)
            {
                return;
            }

            ImGui.SetNextWindowSize(new Vector2(460f, 340f), ImGuiCond.FirstUseEver);
            ImGui.SetNextWindowBgAlpha(0.86f);
            if (ImGui.Begin("Runeshape Recipes###RuneshapeSummaryWin", ref isOpen))
            {
                var best = rows.FirstOrDefault(r => r.HasPrice);
                if (best != null)
                {
                    var (bestVal, bestCur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                        new PoeNinjaPrice { PriceChaos = best.ChaosTotal },
                        displayCurrency);
                    ImGui.TextColored(
                        new Vector4(1f, 0.84f, 0f, 1f),
                        $"Best: {best.Reward} x{best.Qty} — {bestVal} {bestCur}");
                    ImGui.Separator();
                }

                ImGui.SetNextItemWidth(-1f);
                ImGui.InputTextWithHint("##RsFilter", "Filter...", ref searchFilter, 64);

                if (ImGui.BeginChild("##RsRows"))
                {
                    var shown = 0;
                    foreach (var row in rows)
                    {
                        if (!string.IsNullOrWhiteSpace(searchFilter) &&
                            !row.Reward.Contains(searchFilter, StringComparison.OrdinalIgnoreCase) &&
                            !row.RuneSummary.Contains(searchFilter, StringComparison.OrdinalIgnoreCase))
                        {
                            continue;
                        }

                        if (++shown > 150)
                        {
                            break;
                        }

                        if (!row.HasPrice)
                        {
                            ImGui.TextDisabled($"{row.Reward} x{row.Qty}");
                        }
                        else
                        {
                            var (val, cur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                                new PoeNinjaPrice { PriceChaos = row.ChaosTotal },
                                displayCurrency);
                            ImGui.TextUnformatted($"{row.Reward} x{row.Qty}  —  {val} {cur}");
                        }

                        if (!string.IsNullOrEmpty(row.RuneSummary))
                        {
                            ImGui.SameLine();
                            ImGui.TextDisabled($"[{row.RuneSummary}]");
                        }
                    }
                }

                ImGui.EndChild();
            }

            ImGui.End();
        }

        public static void DrawStoneSectionsWindow(
            IReadOnlyList<RuneStoneSection> stones,
            int displayCurrency,
            ref bool isOpen,
            ref string searchFilter,
            ref float minPrice)
        {
            if (!isOpen || stones.Count == 0)
            {
                return;
            }

            ImGui.SetNextWindowSize(new Vector2(460f, 360f), ImGuiCond.FirstUseEver);
            ImGui.SetNextWindowBgAlpha(0.86f);
            if (ImGui.Begin("Runeshape Recipes###RuneshapeSummaryWin", ref isOpen))
            {
                ImGui.SetNextItemWidth(-120f);
                ImGui.InputTextWithHint("##RsFilter", "Filter...", ref searchFilter, 64);
                ImGui.SameLine();
                ImGui.SetNextItemWidth(110f);
                ImGui.InputFloat("##RsMinPrice", ref minPrice, 0f, 0f, "Min %.2f");
                minPrice = Math.Clamp(minPrice, 0f, 10000f);
                                SaveMinPriceIfChanged(minPrice);


                if (ImGui.BeginChild("##RsStoneList"))
                {
                    var orderedStones = stones
                        .OrderByDescending(s => s.Rows.FirstOrDefault(r => r.HasPrice)?.ChaosTotal ?? 0);
                    foreach (var stone in orderedStones)
                    {
                        var best = stone.Rows.FirstOrDefault(r => r.HasPrice);
                        var bestText = "—";
                        if (best != null)
                        {
                            var (bVal, bCur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                                new PoeNinjaPrice { PriceChaos = best.ChaosTotal },
                                displayCurrency);
                            if (minPrice > 0f && bVal < minPrice)
                            {
                                continue;
                            }

                            bestText = $"{FormatCurrencyValue(bVal, bCur)} — {best.Reward} x{best.Qty}";
                        }
                        else if (minPrice > 0f)
                        {
                            continue;
                        }

                        var header = $"#{stone.Index} {bestText} ({stone.Sockets}s)###rs_st_{stone.EntityId}";
                        if (!ImGui.CollapsingHeader(header, ImGuiTreeNodeFlags.None))
                        {
                            continue;
                        }

                        var shown = 0;
                        foreach (var row in stone.Rows)
                        {
                            if (!string.IsNullOrWhiteSpace(searchFilter) &&
                                !row.Reward.Contains(searchFilter, StringComparison.OrdinalIgnoreCase) &&
                                !row.RuneSummary.Contains(searchFilter, StringComparison.OrdinalIgnoreCase))
                            {
                                continue;
                            }

                            if (!row.HasPrice)
                            {
                                if (minPrice > 0f)
                                {
                                    continue;
                                }

                                if (++shown > 40)
                                {
                                    break;
                                }

                                ImGui.TextDisabled($"{row.Reward} x{row.Qty}");
                            }
                            else
                            {
                                var (val, cur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                                    new PoeNinjaPrice { PriceChaos = row.ChaosTotal },
                                    displayCurrency);
                                if (minPrice > 0f && val < minPrice)
                                {
                                    continue;
                                }

                                if (++shown > 40)
                                {
                                    break;
                                }

                                ImGui.TextUnformatted($"{FormatCurrencyValue(val, cur)} — {row.Reward} x{row.Qty}");
                            }

                            if (!string.IsNullOrEmpty(row.RuneSummary))
                            {
                                ImGui.SameLine();
                                ImGui.TextDisabled($"[{row.RuneSummary}]");
                            }
                        }
                    }
                }

                ImGui.EndChild();
            }

            ImGui.End();
        }



        public static void DrawStoneWorldLabels(
            IReadOnlyList<RuneStoneSection> stones,
            Func<Vector3, Vector2> worldToScreen,
            int displayCurrency,
            float minPrice)
        {
            if (stones.Count == 0)
            {
                return;
            }

            var drawList = ImGui.GetBackgroundDrawList();
            var font = ImGui.GetFont();
            var fontSize = ImGui.GetFontSize();

            foreach (var stone in stones)
            {
                var best = stone.Rows.FirstOrDefault(r => r.HasPrice);
                if (best == null)
                {
                    if (minPrice > 0f) continue;
                }

                var label = $"#{stone.Index}";
                if (best != null)
                {
                    var (val, cur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                        new PoeNinjaPrice { PriceChaos = best.ChaosTotal },
                        displayCurrency);
                    if (minPrice > 0f && val < minPrice)
                    {
                        continue;
                    }

                    label = $"#{stone.Index} ({FormatCurrencyValue(val, cur)})";
                }

                var screenPos = worldToScreen(stone.WorldPos);
                if (screenPos.X <= 0f && screenPos.Y <= 0f)
                {
                    continue;
                }

                var textSize = ImGui.CalcTextSize(label);
                var drawPos = new Vector2(
                    screenPos.X - (textSize.X * 0.5f),
                    screenPos.Y - fontSize - 24f);

                drawList.AddRectFilled(
                    drawPos - new Vector2(4f, 2f),
                    drawPos + new Vector2(textSize.X + 4f, fontSize + 2f),
                    0xC0000000u,
                    3f);
                drawList.AddText(font, fontSize, drawPos, 0xFF00D7FFu, label);
            }
        }



        public readonly struct PanelPriceLabel
        {
            public PanelPriceLabel(IntPtr elementAddress, double chaosTotal)
            {
                this.ElementAddress = elementAddress;
                this.ChaosTotal = chaosTotal;
            }

            public IntPtr ElementAddress { get; }

            public double ChaosTotal { get; }
        }

        public static bool IsPanelTitle(string text)
        {
            var trimmed = (text ?? string.Empty).Trim();
            return string.Equals(trimmed, "Runeshape Combinations", StringComparison.OrdinalIgnoreCase) ||
                   string.Equals(trimmed, "Рунотворческие комбинации", StringComparison.OrdinalIgnoreCase);
        }

        public static void DrawPanelPrices(
            IReadOnlyList<PanelPriceLabel> labels,
            Vector2 clipMin,
            Vector2 clipMax,
            int displayCurrency,
            float minPrice)
        {
            if (labels.Count == 0)
            {
                return;
            }

            var bestChaos = labels.Max(x => x.ChaosTotal);
            var drawList = ImGui.GetBackgroundDrawList();
            var font = ImGui.GetFont();
            var fontSize = ImGui.GetFontSize();

            foreach (var item in labels)
            {
                var (val, cur) = PoeNinjaPriceFetcher.GetDisplayPrice(
                    new PoeNinjaPrice { PriceChaos = item.ChaosTotal },
                    displayCurrency);
                if (minPrice > 0f && val < minPrice)
                {
                    continue;
                }

                if (!PluginUiElementReflection.TryGetAbsoluteRect(item.ElementAddress, out var pos, out var size))
                {
                    continue;
                }

                var centerY = pos.Y + (size.Y * 0.5f);
                if (centerY < clipMin.Y || centerY > clipMax.Y || pos.X < clipMin.X || pos.X > clipMax.X)
                {
                    continue;
                }

                var text = FormatCurrencyValue(val, cur);
                var textSize = ImGui.CalcTextSize(text);
                var drawPos = new Vector2(
                    Math.Max(8f, pos.X - textSize.X - 240f),
                    pos.Y + ((size.Y - fontSize) * 0.5f));
                var isBest = bestChaos > 0 && Math.Abs(item.ChaosTotal - bestChaos) < 0.0001;
                var color = isBest ? 0xFF00D7FFu : 0xFFFFFFFFu;

                drawList.AddRectFilled(
                    drawPos - new Vector2(4f, 1f),
                    drawPos + new Vector2(textSize.X + 4f, fontSize + 1f),
                    0xC8000000u,
                    3f);
                drawList.AddText(font, fontSize, drawPos, color, text);
            }
        }
    }
}
