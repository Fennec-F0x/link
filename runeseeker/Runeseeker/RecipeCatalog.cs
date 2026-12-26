namespace Runeseeker
{
    using System;
    using System.Collections.Generic;
    using System.IO;
    using Newtonsoft.Json.Linq;

    public sealed class ExpeditionRecipe
    {
        public string RewardName = string.Empty;
        public string RuneSummary = string.Empty;
        public int MinLevel;
        public int MaxLevel = 100;
        public int[] RuneIndices = Array.Empty<int>();
    }

    public sealed class RecipeCatalog
    {
        public readonly List<ExpeditionRecipe> Recipes = new();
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
                        RuneSummary = string.Join(" + ", names),
                        MinLevel = item["minLevel"]?.Value<int>() ?? 0,
                        MaxLevel = item["maxLevel"]?.Value<int>() ?? 100,
                        RuneIndices = idxArr,
                    });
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
            ExpeditionRecipe r, int areaLevel, int sockets, int anchorRuneIdx, int anchorSlot = -1) =>
            areaLevel >= r.MinLevel && areaLevel <= r.MaxLevel &&
            r.RuneIndices.Length == sockets &&
            (anchorRuneIdx < 0 || (anchorSlot >= 0 && anchorSlot < r.RuneIndices.Length
                ? r.RuneIndices[anchorSlot] == anchorRuneIdx
                : Array.IndexOf(r.RuneIndices, anchorRuneIdx) >= 0));

    }
}
