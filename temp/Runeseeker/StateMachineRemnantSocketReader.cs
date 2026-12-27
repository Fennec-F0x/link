namespace Runeseeker
{
    using System;
    using System.Reflection;
    using System.Text;
    using GameHelper;
    using GameHelper.RemoteObjects.Components;
    using GameHelper.RemoteObjects.States.InGameStateObjects;
    using GameOffsets.Natives;

    public sealed class StateMachineRemnantSocketReader : IRemnantSocketReader
    {
        private const BindingFlags Flags =
            BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
        private static object? cachedHandle;
        private static MethodInfo? rmVec, rmPtr, rmInt, rmArr, rvLong, rvInt;

        public bool TryRead(Entity entity, out RemnantSocketState state)
        {
            state = default;
            if (!entity.TryGetComponent<StateMachine>(out var sm)) return false;
            var usedFallback = !sm.TryGetRuneStationInfo(out var sockets, out var anchorSlot, out var anchorRuneIdx) || sockets <= 0;
            long activated = 0;
            var rerolled = false;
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
                }
            }

            var carryMask = 0;
            long lockedRecipePtr = 0;
            string[]? lockedRunes = null;
            if (!usedFallback)
                ReadStationExtra(sm.Address, sockets, anchorSlot, out carryMask, out lockedRecipePtr, out lockedRunes);
            if (lockedRecipePtr != 0) rerolled = true;
            state = new RemnantSocketState(
                sockets, anchorSlot, anchorRuneIdx, carryMask, activated, rerolled, usedFallback, lockedRecipePtr, lockedRunes);
            return sockets > 0;
        }

        private static void ReadStationExtra(
            IntPtr smAddress, int sockets, int anchorSlot,
            out int mask, out long lockedRecipePtr, out string[]? lockedRunes)
        {
            mask = 0;
            lockedRecipePtr = 0;
            lockedRunes = null;
            try
            {
                if (cachedHandle == null)
                {
                    cachedHandle = Core.Process.GetType().GetProperty("Handle", Flags)?.GetValue(Core.Process);
                    if (cachedHandle == null) return;
                    var hType = cachedHandle.GetType();
                    rmVec = hType.GetMethod("ReadMemory", Flags, new[] { typeof(IntPtr) })?.MakeGenericMethod(typeof(StdVector));
                    rmPtr = hType.GetMethod("ReadMemory", Flags, new[] { typeof(IntPtr) })?.MakeGenericMethod(typeof(IntPtr));
                    rmInt = hType.GetMethod("ReadMemory", Flags, new[] { typeof(IntPtr) })?.MakeGenericMethod(typeof(int));
                    rmArr = hType.GetMethod("ReadMemoryArray", Flags, new[] { typeof(IntPtr), typeof(int) })?.MakeGenericMethod(typeof(byte));
                    rvLong = hType.GetMethod("ReadStdVector", Flags, new[] { typeof(StdVector) })?.MakeGenericMethod(typeof(long));
                    rvInt = hType.GetMethod("ReadStdVector", Flags, new[] { typeof(StdVector) })?.MakeGenericMethod(typeof(int));
                }
                var h = cachedHandle;
                if (smAddress == IntPtr.Zero || rmVec == null || rmPtr == null || rmInt == null || rmArr == null || rvLong == null || rvInt == null) return;


                var listeners = (StdVector)rmVec.Invoke(h, new object[] { smAddress + 0x20 })!;
                var nodes = (long[]?)rvLong.Invoke(h, new object[] { listeners }) ?? [];
                if (nodes.Length == 0 || nodes[0] == 0) return;
                var sub = (IntPtr)rmPtr.Invoke(h, new object[] { new IntPtr(nodes[0]) })!;
                if (sub == IntPtr.Zero) return;
                var station = sub - 0xA0;

                var hasLocked = (int)rmInt.Invoke(h, new object[] { station + 0x5C })!;
                if (hasLocked != 0)
                {
                    lockedRecipePtr = ((IntPtr)rmPtr.Invoke(h, new object[] { station + 0x60 })!).ToInt64();
                    if (lockedRecipePtr != 0)
                    {
                        var recRaw = (byte[])rmArr.Invoke(h, new object[] { new IntPtr(lockedRecipePtr), 0x18 })!;
                        int rCnt = BitConverter.ToInt32(recRaw, 0x08);
                        long rArrPtr = BitConverter.ToInt64(recRaw, 0x10);
                        if (rCnt is > 0 and <= 16 && rArrPtr != 0)
                        {
                            var pairs = (byte[])rmArr.Invoke(h, new object[] { new IntPtr(rArrPtr), rCnt * 16 })!;
                            var names = new string[rCnt];
                            for (int i = 0; i < rCnt; i++)
                            {
                                long rowPtr = BitConverter.ToInt64(pairs, i * 16);
                                if (rowPtr == 0) { names[i] = string.Empty; continue; }
                                long strPtr = ((IntPtr)rmPtr.Invoke(h, new object[] { new IntPtr(rowPtr) })!).ToInt64();
                                if (strPtr == 0) { names[i] = string.Empty; continue; }
                                var sBytes = (byte[])rmArr.Invoke(h, new object[] { new IntPtr(strPtr), 96 })!;
                                names[i] = Encoding.Unicode.GetString(sBytes).Split('\0')[0];
                            }
                            lockedRunes = names;
                        }
                    }
                }

                var carryVec = (StdVector)rmVec.Invoke(h, new object[] { station + 0x40 })!;
                if (carryVec.First == IntPtr.Zero || carryVec.Last <= carryVec.First ||
                    carryVec.TotalElements(sizeof(int)) is <= 0 or > 16)
                    return;

                var slots = (int[]?)rvInt.Invoke(h, new object[] { carryVec }) ?? [];
                foreach (var slot in slots)
                    if ((uint)slot < (uint)sockets && slot != anchorSlot)
                        mask |= 1 << slot;
            }
            catch
            {
                mask = 0;
                lockedRecipePtr = 0;
                lockedRunes = null;
            }
        }
    }
}
