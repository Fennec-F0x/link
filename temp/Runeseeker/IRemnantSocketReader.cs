namespace Runeseeker
{
    using GameHelper.RemoteObjects.States.InGameStateObjects;

    public readonly record struct RemnantSocketState(
        int Sockets,
        int AnchorSlot,
        int AnchorRuneIdx,
        int CarrySlotsMask,
        long ActivatedState,
        bool IsRerolled,
        bool UsedFallback,
        long LockedRecipePtr = 0,
        string[]? LockedRuneNames = null);

    public interface IRemnantSocketReader
    {
        bool TryRead(Entity entity, out RemnantSocketState state);
    }
}
