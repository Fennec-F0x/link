namespace Runeseeker
{
    using System;
    using GameHelper.RemoteObjects.Components;
    using GameHelper.RemoteObjects.States.InGameStateObjects;

    public sealed class StateMachineRemnantSocketReader : IRemnantSocketReader
    {
        public bool TryRead(Entity entity, out RemnantSocketState state)
        {
            state = default;
            if (!entity.TryGetComponent<StateMachine>(out var sm)) return false;
            var usedFallback = !sm.TryGetRuneStationInfo(out var sockets, out var anchorSlot, out var anchorRuneIdx) || sockets <= 0;
            long activated = 0;
            var rerolled = false;
            var carryMask = 0;
            if (sm.States != null)
            {
                foreach (var st in sm.States)
                {
                    if (usedFallback && string.Equals(st.Name, "sockets", StringComparison.OrdinalIgnoreCase))
                        sockets = (int)st.Value;
                    else if (string.Equals(st.Name, "activated", StringComparison.OrdinalIgnoreCase))
                        activated = st.Value;
                    else if (string.Equals(st.Name, "is_rerolled", StringComparison.OrdinalIgnoreCase))
                        rerolled = st.Value != 0;
                    else if (string.Equals(st.Name, "carry_slots_mask", StringComparison.OrdinalIgnoreCase))
                        carryMask = (int)st.Value;
                }
            }
            if (anchorSlot >= 0 && anchorSlot < 31) carryMask &= ~(1 << anchorSlot);
            state = new RemnantSocketState(sockets, anchorSlot, anchorRuneIdx, carryMask, activated, rerolled, usedFallback);
            return sockets > 0;
        }
    }
}
