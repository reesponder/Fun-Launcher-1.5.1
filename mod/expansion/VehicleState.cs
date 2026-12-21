using System;
using System.Globalization;
using System.IO.MemoryMappedFiles;
using System.Text;

namespace DoorBreachExpansion
{
    internal sealed class VehicleState
    {
        internal Guid Id;
        internal ulong Model;
        internal int State, Locked;
        internal readonly double?[] Data = new double?[9];
        internal string Plate;
        internal uint[] ModItems;
        private const int ModCapacity = 32;

        private static bool ValidPlate(string value)
        {
            if (string.IsNullOrEmpty(value) || value.Length > 8) return false;
            foreach (char ch in value)
                if (ch != ' ' && (ch < 'A' || ch > 'Z') && (ch < '0' || ch > '9')) return false;
            return true;
        }

        internal bool IsSane()
        {
            if (Model == 0 || State < 1 || State > 6 || Locked < 0 || Locked > 1 || (Plate != null && !ValidPlate(Plate)))
                return false;
            if (ModItems != null && (ModItems.Length > ModCapacity || Array.IndexOf(ModItems, 0u) >= 0)) return false;
            for (int i = 0; i < Data.Length; i++)
            {
                if (!Data[i].HasValue) { if (i < 4) return false; continue; }
                double value = Data[i].Value;
                if (double.IsNaN(value) || double.IsInfinity(value) || Math.Abs(value) > 50000) return false;
            }
            return true;
        }

        internal string ParkingLocation()
        {
            if (State == 3 || !Data[0].HasValue || !Data[1].HasValue || !Data[2].HasValue || !Data[3].HasValue)
                return null;
            if (BayAt(1452.7, 1223.75) || BayAt(1448.2, 1223.4)) return "vice-beach-bay";
            if (EstateBayAt(-7439.50, 425.65, 2.84, 1.94)) return "capri-estate";
            if (EstateBayAt(808.95, 1388.50, 2.88, 2.57)) return "rialto-estate";
            return null;
        }

        internal bool IsParkingAt(string listing)
        {
            return (State == 4 && listing == "vice-beach-bay") || (State == 5 && listing == "capri-estate") ||
                (State == 6 && listing == "rialto-estate");
        }

        private bool EstateBayAt(double east, double north, double ground, double axis)
        {
            double x = Data[0].Value - east, y = Data[1].Value - north;
            double cosine = Math.Cos(axis), sine = Math.Sin(axis);
            return Math.Abs(cosine*x + sine*y) < 2.3 && Math.Abs(-sine*x + cosine*y) < 2.6 &&
                Math.Abs(Data[2].Value - ground) < 0.9;
        }

        private bool BayAt(double east, double north)
        {
            double x = Data[0].Value - east, y = Data[1].Value - north;
            return Math.Abs(0.991*x + 0.133*y) < 2.1 && Math.Abs(-0.133*x + 0.991*y) < 1.0 &&
                Math.Abs(Data[2].Value - 2.9) < 0.7 && Math.Abs(Math.Sin(Data[3].Value)) > 0.86;
        }

        internal static VehicleState Read(MemoryMappedViewAccessor view, int offset)
        {
            var bytes = new byte[16];
            view.ReadArray(offset, bytes, 0, bytes.Length);
            var state = new VehicleState { Id = new Guid(bytes), Model = view.ReadUInt64(offset + 16),
                State = view.ReadInt32(offset + 24), Locked = view.ReadInt32(offset + 68) };
            int present = view.ReadInt32(offset + 28);
            for (int i = 0; i < state.Data.Length; ++i)
                if ((present & (1 << i)) != 0) state.Data[i] = view.ReadSingle(offset + 32 + 4*i);
            int look = view.ReadInt32(offset + 80), count = view.ReadInt32(offset + 84);
            if ((look & 1) != 0 && count >= 0 && count <= ModCapacity)
            {
                state.ModItems = new uint[count];
                view.ReadArray(offset + 88, state.ModItems, 0, count);
            }
            if ((look & 2) != 0)
            {
                var plateBytes = new byte[8];
                view.ReadArray(offset + 72, plateBytes, 0, plateBytes.Length);
                string plate = Encoding.ASCII.GetString(plateBytes).Trim('\0', ' ');
                if (ValidPlate(plate)) state.Plate = plate;
            }
            return state;
        }

        internal static void Write(MemoryMappedViewAccessor view, int offset, VehicleState state)
        {
            var bytes = (state == null ? Guid.Empty : state.Id).ToByteArray();
            view.WriteArray(offset, bytes, 0, bytes.Length);
            view.Write(offset + 16, state == null ? 0UL : state.Model);
            view.Write(offset + 24, state == null ? 0 : state.State);
            int present = 0;
            for (int i = 0; i < 9; ++i)
            {
                if (state != null && state.Data[i].HasValue) present |= 1 << i;
                view.Write(offset + 32 + 4*i, state != null && state.Data[i].HasValue ? (float)state.Data[i].Value : 0f);
            }
            view.Write(offset + 28, present);
            view.Write(offset + 68, state == null ? 0 : state.Locked);
            int look = 0, count = 0;
            if (state != null && state.ModItems != null && state.ModItems.Length <= ModCapacity)
            {
                view.WriteArray(offset + 88, state.ModItems, 0, state.ModItems.Length);
                look |= 1;
                count = state.ModItems.Length;
            }
            if (state != null && ValidPlate(state.Plate))
            {
                var plateBytes = Encoding.ASCII.GetBytes(state.Plate.PadRight(8));
                view.WriteArray(offset + 72, plateBytes, 0, plateBytes.Length);
                look |= 2;
            }
            view.Write(offset + 80, look);
            view.Write(offset + 84, count);
        }

        internal static VehicleState ReadStored(Sqlite.Statement row)
        {
            var state = new VehicleState
            {
                Id = Guid.Parse(row.Text(0)), Model = ulong.Parse(row.Text(1), NumberStyles.HexNumber),
                Locked = (int)row.Number(11), State = (int)row.Number(12)
            };
            for (int i = 0; i < state.Data.Length; ++i) state.Data[i] = row.ReadReal(2 + i);
            string plate = row.OptionalText(13);
            if (ValidPlate(plate)) state.Plate = plate;
            string modItems = row.OptionalText(14);
            if (modItems != null)
            {
                string[] parts = modItems.Length == 0 ? new string[0] : modItems.Split(',');
                if (parts.Length <= ModCapacity)
                {
                    var values = new uint[parts.Length];
                    bool valid = true;
                    for (int i = 0; i < values.Length; ++i)
                        valid &= uint.TryParse(parts[i], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out values[i]) && values[i] != 0;
                    if (valid) state.ModItems = values;
                }
            }
            return state;
        }

        internal string ModItemsText()
        {
            return ModItems == null ? null : string.Join(",", Array.ConvertAll(ModItems, value => value.ToString("X8")));
        }
    }
}
