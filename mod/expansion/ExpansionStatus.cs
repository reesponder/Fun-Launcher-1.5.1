using System;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Threading;

namespace DoorBreachExpansion
{
    internal sealed class ExpansionFrame
    {
        internal int GamePid, Features, Conditions, Lineage, Character, CommandState, CommandResult;
        internal uint Tick;
        internal long Epoch, Wallet, Generation, Revision;
        internal Guid Profile, Binding;

        internal bool IsFresh(uint now) { return Tick != 0 && unchecked(now - Tick) <= 2500; }
        internal bool CanBind(uint now) { return IsFresh(now) && Lineage == 2 && Generation > 0 && CommandState != 1 && CommandState != 2; }

        internal string Describe(uint now)
        {
            if (!IsFresh(now)) return "Game paused or loading. Waiting for data.";
            string save = "waiting for data";
            if (Lineage == 0) save = "save API unavailable";
            else if (Lineage == 2) save = "unlinked";
            else if (Lineage == 3) save = "linked";
            else if (Lineage == 4) save = "unverified";
            string name = Character == 3 ? "Jason" : Character == 2 ? "Lucia" : "unavailable";
            string area = (Conditions & 16) != 0 ? "Free roam" : "Interactions paused";
            return string.Format("Save #{0} · {1}\r\n{2} · {3}\r\nCash {4}",
                Generation, save, name, area, Amount(Wallet, 8));
        }

        private string Amount(long amount, int mask)
        {
            return (Features & mask) != 0 && amount >= 0 ? "$" + amount.ToString("N0", System.Globalization.CultureInfo.InvariantCulture) : "unavailable";
        }
    }

    internal static class ExpansionStatus
    {
        private const string MappingName = @"Local\GtaDoorBreach.Expansion.2";
        private const int Size = 184;
        private const int Magic = 0x44584231;

        internal static ExpansionFrame Read(int expectedPid)
        {
            if (expectedPid <= 0) return null;
            try
            {
                using (var file = MemoryMappedFile.OpenExisting(MappingName, MemoryMappedFileRights.Read))
                using (var view = file.CreateViewAccessor(0, Size, MemoryMappedFileAccess.Read))
                    return Read(view, expectedPid);
            }
            catch (IOException) { return null; }
            catch (ArgumentException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
        }

        private static ExpansionFrame Read(MemoryMappedViewAccessor view, int expectedPid)
        {
            int sequence = view.ReadInt32(16);
            if ((sequence & 1) != 0 || view.ReadInt32(0) != Magic ||
                view.ReadInt32(4) != Size || view.ReadInt32(8) != 2 || view.ReadInt32(12) != expectedPid)
                return null;

            var frame = new ExpansionFrame
            {
                GamePid = expectedPid, Tick = view.ReadUInt32(20), Features = view.ReadInt32(24),
                Conditions = view.ReadInt32(28), Lineage = view.ReadInt32(32), Character = view.ReadInt32(36),
                Epoch = view.ReadUInt32(40) | ((long)view.ReadUInt32(44) << 32),
                Wallet = view.ReadInt64(48), Generation = view.ReadInt64(64),
                Revision = view.ReadInt64(72), CommandState = view.ReadInt32(112), CommandResult = view.ReadInt32(116),
                Profile = ReadId(view, 80), Binding = ReadId(view, 96),
            };
            Thread.MemoryBarrier();
            return sequence == view.ReadInt32(16) && view.ReadInt32(0) == Magic ? frame : null;
        }

        internal static bool QueueBinding(ExpansionFrame old, Tuple<Guid, Guid> ids, int processId, uint now)
        {
            try
            {
                using (var file = MemoryMappedFile.OpenExisting(MappingName, MemoryMappedFileRights.ReadWrite))
                using (var view = file.CreateViewAccessor(0, Size, MemoryMappedFileAccess.ReadWrite))
                {
                    var current = Read(view, old.GamePid);
                    if (current == null || !current.CanBind(now) || current.Epoch != old.Epoch ||
                        current.Generation != old.Generation) return false;
                    view.Write(116, 0);
                    view.Write(120, processId);
                    view.Write(124, 1);
                    view.Write(128, current.Epoch);
                    view.Write(136, current.Generation);
                    WriteId(view, 144, ids.Item1);
                    WriteId(view, 160, ids.Item2);
                    view.Write(176, 0L);
                    Thread.MemoryBarrier();
                    view.Write(112, 1);
                    return true;
                }
            }
            catch (IOException) { return false; }
            catch (ArgumentException) { return false; }
            catch (UnauthorizedAccessException) { return false; }
        }

        private static Guid ReadId(MemoryMappedViewAccessor view, int offset)
        {
            var bytes = new byte[16];
            view.ReadArray(offset, bytes, 0, bytes.Length);
            return new Guid(bytes);
        }

        private static void WriteId(MemoryMappedViewAccessor view, int offset, Guid id)
        {
            var bytes = id.ToByteArray();
            view.WriteArray(offset, bytes, 0, bytes.Length);
        }
    }
}
