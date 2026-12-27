namespace Runeseeker
{
    using Newtonsoft.Json.Linq;
    using System;
    using System.Collections.Generic;
    using System.IO;
    using System.Linq;

    public sealed class ExpeditionRecipe
    {
        public string RewardName = string.Empty;
        public int RewardCount = 1;
        public string RuneSummary = string.Empty;
        public int MinLevel;
        public int MaxLevel = 100;
        public int[] RuneIndices = Array.Empty<int>();
    }

    public sealed class RecipeCatalog
    {
        public readonly List<ExpeditionRecipe> Recipes = new();
        private static readonly HashSet<(int Rune, int Pos, int Size)> ValidAnchors = new();
        public readonly Dictionary<int, string> RuneNames = new();
        private readonly Dictionary<string, float> defaultWeights = new(StringComparer.OrdinalIgnoreCase);
        public float[] RuneWeightsByIndex = Array.Empty<float>();
        public void Load(string pluginDir, Dictionary<string, float> userWeights)
        {
            this.Recipes.Clear();
            this.RuneNames.Clear();
            this.defaultWeights.Clear();
            var path = Path.Join(pluginDir, "expedition2_recipes.json");
            if (!File.Exists(path)) return;
            var root = JObject.Parse(File.ReadAllText(path));
            if (root["runes"] is JObject rm)
                foreach (var p in rm.Properties())
                    if (int.TryParse(p.Name, out int rIdx))
                        this.RuneNames[rIdx] = p.Value.ToString().Trim();
            if (root["runeWeights"] is JObject rw)
                foreach (var p in rw.Properties())
                    if (p.Value.Type is JTokenType.Float or JTokenType.Integer)
                        this.defaultWeights[p.Name.Trim()] = (float)p.Value;
            if (root["recipes"] is JArray arr)
            {
                foreach (var item in arr)
                {
                    var idxArr = item["runeIdx"]?.ToObject<int[]>() ?? Array.Empty<int>();
                    var names = item["runes"]?.ToObject<string[]>() ?? Array.Empty<string>();
                    for (int i = 0; i < names.Length; i++) names[i] = names[i].Trim();
                    var rewardObj = item["reward"] as JObject;
                    var reward = (rewardObj?["name"]?.ToString() ?? item["description"]?.ToString() ?? string.Empty).Trim();
                    this.Recipes.Add(new ExpeditionRecipe
                    {
                        RewardName = reward,
                        RewardCount = Math.Max(1, item["rewardCount"]?.Value<int>() ?? 1),
                        RuneSummary = string.Join(" + ", names),
                        MinLevel = item["minLevel"]?.Value<int>() ?? 0,
                        MaxLevel = item["maxLevel"]?.Value<int>() ?? 100,
                        RuneIndices = idxArr,
                    });
                }

                ValidAnchors.Clear();
                if (root["runeWeights"] is JArray weights)
                {
                    foreach (var w in weights.OfType<JObject>())
                    {
                        int rune = w.Value<int?>("rune") ?? -1;
                        int pos = w.Value<int?>("pos") ?? -1;
                        int size = w.Value<int?>("size") ?? -1;
                        int minLevel = w.Value<int?>("minLevel") ?? 1;
                        if (rune >= 0 && pos >= 1 && size >= 1 && minLevel < 100)
                            ValidAnchors.Add((rune, pos, size));
                    }
                }

            }
            this.RebuildWeightTable(userWeights);
        }
        private void RegisterRuneNames(int[] indices, string summary)
        {
            if (indices.Length == 0 || string.IsNullOrWhiteSpace(summary)) return;
            var parts = summary.Split(new[] { '+', ',', '/', '|' }, StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
            for (var i = 0; i < indices.Length && i < parts.Length; i++)
                if (indices[i] >= 0 && !this.RuneNames.ContainsKey(indices[i]))
                    this.RuneNames[indices[i]] = parts[i];
        }

        public void RebuildWeightTable(Dictionary<string, float> userWeights)
        {
            var maxIdx = 0;
            foreach (var k in this.RuneNames.Keys)
                if (k > maxIdx) maxIdx = k;
            this.RuneWeightsByIndex = new float[maxIdx + 1];
            foreach (var (idx, name) in this.RuneNames)
                this.RuneWeightsByIndex[idx] = userWeights.TryGetValue(name, out var u)
                    ? u
                    : (this.defaultWeights.TryGetValue(name, out var d) ? d : 0f);
        }

        public static bool Matches(
            ExpeditionRecipe r, int areaLevel, int sockets, int anchorRuneIdx, int anchorSlot = -1)
        {
            int size = r.RuneIndices.Length;
            if (size < 3 || (sockets > 0 && size > sockets)) return false;
            if (areaLevel > 0 && (areaLevel < r.MinLevel || areaLevel > r.MaxLevel)) return false;
            bool anchored = anchorRuneIdx >= 0 && anchorSlot >= 0;
            if (anchored && (anchorSlot >= size || r.RuneIndices[anchorSlot] != anchorRuneIdx)) return false;
            if (anchored && ValidAnchors.Count > 0 && !ValidAnchors.Contains((anchorRuneIdx, anchorSlot + 1, size))) return false;
            return true;
        }

    }
}
