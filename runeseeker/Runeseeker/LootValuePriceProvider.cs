namespace Runeseeker
{
    using System;
    using System.Collections.Generic;
    using System.IO;
    using System.Linq;
    using System.Reflection;
    using Newtonsoft.Json.Linq;

    public sealed class LootValuePriceProvider : IPriceProvider
    {
        private readonly Dictionary<string, double> cache = new(StringComparer.OrdinalIgnoreCase);
        private readonly Dictionary<string, double> fallback = new(StringComparer.OrdinalIgnoreCase);
        private readonly string snapshotPath;
        private MethodInfo? getPriceMethod;
        private MethodInfo? getDisplayMethod;
        private PropertyInfo? priceChaosProp;
        private Type? priceDtoType;
        private bool resolved;

        public LootValuePriceProvider(string pluginDir)
        {
            this.snapshotPath = Path.Join(pluginDir, "price_snapshot.json");
            this.LoadFallbackSnapshot();
        }

            private void EnsureFetcher()
        {
            if (this.resolved) return;
            this.resolved = true;
            var asm = AppDomain.CurrentDomain.GetAssemblies()
                .FirstOrDefault(a => a.GetType("LootValue.PoeNinjaPriceFetcher", false) != null);
            var fetcher = asm?.GetType("LootValue.PoeNinjaPriceFetcher", false);
            this.priceDtoType = asm?.GetType("LootValue.PoeNinjaPrice", false);
            this.priceChaosProp = this.priceDtoType?.GetProperty("PriceChaos");
            this.getPriceMethod = fetcher?.GetMethods(BindingFlags.Public | BindingFlags.Static)
                .FirstOrDefault(m => m.Name == "GetPrice" && m.GetParameters().Length >= 1);
            this.getDisplayMethod = fetcher?.GetMethod("GetDisplayPrice", BindingFlags.Public | BindingFlags.Static);
        }

        public bool TryGetChaosPrice(string itemName, out double priceChaos)
        {
            priceChaos = 0;
            if (string.IsNullOrWhiteSpace(itemName)) return false;
            if (this.cache.TryGetValue(itemName, out priceChaos)) return priceChaos > 0;
            this.EnsureFetcher();
            if (this.getPriceMethod != null && this.priceChaosProp != null)
            {
                var args = new object?[this.getPriceMethod.GetParameters().Length];
                args[0] = itemName;
                var dto = this.getPriceMethod.Invoke(null, args);
                if (dto != null && this.priceChaosProp.GetValue(dto) is double val && val > 0)
                    return (this.cache[itemName] = priceChaos = val) > 0;
            }
            return this.fallback.TryGetValue(itemName, out priceChaos) && priceChaos > 0;
        }
        public (double Value, string Currency) FormatDisplay(double priceChaos, int displayCurrency)
        {
            this.EnsureFetcher();
            if (this.getDisplayMethod != null && this.priceDtoType != null && this.priceChaosProp != null)
            {
                var dto = Activator.CreateInstance(this.priceDtoType);
                if (dto != null)
                {
                    this.priceChaosProp.SetValue(dto, priceChaos);
                    if (this.getDisplayMethod.Invoke(null, new[] { dto, displayCurrency }) is ValueTuple<double, string> res)
                        return res;
                }
            }
            return displayCurrency == 0 ? (priceChaos / 100.0, "divine") : (priceChaos, "chaos");
        }

        public void ClearCache() => this.cache.Clear();

        private void LoadFallbackSnapshot()
        {
            if (!File.Exists(this.snapshotPath)) return;
            try
            {
                foreach (var prop in JObject.Parse(File.ReadAllText(this.snapshotPath)).Properties())
                    if (prop.Value.Type is JTokenType.Float or JTokenType.Integer)
                        this.fallback[prop.Name] = (double)prop.Value;
            }
            catch { }
        }
    }
}
