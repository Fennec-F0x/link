namespace Runeseeker
{
    using System.Collections.Generic;
    using GameHelper.Plugin;

    public sealed class RewardTierRule
    {
        public float MinChaos { get; set; }
        public float Weight { get; set; }
    }

    public sealed class RuneseekerSettings : IPSettings
    {
        public int DisplayCurrency = 0;
        public int PlannerMode = 1;
        public bool PauseAutoRebuild;
        public float BaseBlastRadius = 37f;
        public float BasePlacementRange = 108f;
        public int BaseCharges = 15;
        public float RadiusOffset;
        public float PlacementRangeOffset;
        public int ChargesOffset;
        public int RadiusStatId = 13234;
        public int PlacementRangeStatId = 13448;
        public int ChargesStatId = 13236;
        public int DuplicatedRunicMonstersStatId = 21301;
        public float MinRewardPriceChaos = 20f;
        public float EarlyStepMultiplier = 0.15f;
        public float DuplicatedRunicMultiplier = 2.0f;
        public float RerollExpectedValue = 0.5f;
        public float SnapTolerance = 6f;
        public int MaxBlockedLineCells = 2;
        public float ChangePenalty = 1.5f;
        public int BeamWidth = 96;
        public int ReplanMode;
        public float LargeMapScaleMultiplier = 1f;
        public float LargeMapOffsetX;
        public float LargeMapOffsetY;
        public bool ShowRecipesWindowOnMapEnter = true;
        public bool ShowIdsOnRemnants;
        public bool ShowMarkersOnMinimap;
        public bool ConsiderRerolls = false;
        public int Mode2Strategy;
        public bool IncludeRewardTiers = true;
        public bool FullRebuildNoPenalty;
        public bool IgnoreWavesInUniqueMode;
        public int MinFinalSockets;
        public bool ShowSummaryWindow;
        public string ActiveProfile = "Default";
        public Dictionary<string, int[]> SavedProfiles = new();
        public bool ShowRemnantOutsideLabels = true;
        public Dictionary<string, float> RuneWeightsByName = new();
        public List<RewardTierRule> RewardTiers = new()
        {
            new RewardTierRule { MinChaos = 100f, Weight = 4f },
            new RewardTierRule { MinChaos = 1000f, Weight = 25f },
        };

    }
}
