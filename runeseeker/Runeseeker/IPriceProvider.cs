namespace Runeseeker
{
    public interface IPriceProvider
    {
        bool TryGetChaosPrice(string itemName, out double priceChaos);

        (double Value, string Currency) FormatDisplay(double priceChaos, int displayCurrency);

        void ClearCache();
    }
}
