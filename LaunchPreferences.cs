using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;

internal sealed class LaunchPreferences
{
    internal const string ProfileKeys = "3M4DXRAWS";
    internal static readonly int[] Delays = { 3, 6, 10, 15, 30 };
    internal char Profile = Launcher.DefaultProfile;
    internal bool Auto = true, Remember = true, NewestFirst = true;
    internal bool CloseCodex = true, CloseBrave = true, CloseChrome = true, CloseOthers = true;
    private static readonly string[] BuiltInPlaces = {
        "Continue from save", "Vice City Central Coast", "Vice Keys Waterfront",
        "Grassrivers", "Port Gellhorn", "Mount Kalaga"
    };
    internal static readonly string[] Places = LoadPlaces();
    private static string[] LoadPlaces()
    {
        var names = new List<string>(BuiltInPlaces);
        string file = Path.Combine(Launcher.AppFolder, @"plugins\FunStartingLocations.tsv");
        try {
            if (!File.Exists(file)) return names.ToArray();
            foreach (string line in File.ReadLines(file)) {
                string[] fields = line.Split('\t');
                int slot;
                if (fields.Length != 5 || !int.TryParse(fields[0], out slot) ||
                    slot != names.Count - BuiltInPlaces.Length + 1 || slot > 10) break;
                bool valid = fields[4].Length > 0 && fields[4].Length <= 70;
                for (int i=1; i<=3; i++) {
                    float v;
                    valid &= float.TryParse(fields[i],NumberStyles.Float,CultureInfo.InvariantCulture,out v) &&
                        !float.IsNaN(v) && Math.Abs(v) < (i==3 ? 4000 : 30000);
                }
                if (!valid) break;
                names.Add(fields[4]);
            }
        } catch (IOException) { } catch (UnauthorizedAccessException) { }
        return names.ToArray();
    }
    // Remember the chosen start together with the other launcher preferences.
    internal int Destination;
    internal int Delay = 6;
    internal string Tab = "Play", Session = "";
    private readonly string directory;
    private string SettingsPath { get { return Path.Combine(directory, "launcher-settings.ini"); } }

    internal LaunchPreferences(string directory) { this.directory = directory; }

    internal void Load()
    {
        if (!File.Exists(SettingsPath)) {
            string legacy = Path.Combine(directory, "launcher-auto.txt");
            if (File.Exists(legacy)) Auto = File.ReadAllText(legacy).Trim() != "0";
            return;
        }
        foreach (string line in File.ReadAllLines(SettingsPath)) {
            int split = line.IndexOf('=');
            if (split < 1) continue;
            string value = line.Substring(split + 1);
            switch (line.Substring(0, split)) {
                case "profile": if (value.Length == 1 && ProfileKeys.Contains(value)) Profile = value[0]; break;
                case "destination": int location; if (int.TryParse(value, out location) && location >= 0 && location < Places.Length) Destination = location; break;
                case "delay": int delay; if (int.TryParse(value, out delay) && Array.IndexOf(Delays, delay) >= 0) Delay = delay; break;
                case "auto": Auto = value != "0"; break;
                case "remember": Remember = value != "0"; break;
                case "closeCodex": CloseCodex = value == "1"; break;
                case "closeBrave": CloseBrave = value == "1"; break;
                case "closeChrome": CloseChrome = value == "1"; break;
                case "closeOthers": CloseOthers = value == "1"; break;
                case "newest": NewestFirst = value != "0"; break;
                case "tab": if (Array.IndexOf(new[]{"Play","Profiles","Sessions","Route","Settings"}, value) >= 0) Tab = value; break;
                case "session": DateTime date; if (DateTime.TryParseExact(value, "yyyy-MM-dd_HH-mm-ss", CultureInfo.InvariantCulture, DateTimeStyles.None, out date)) Session = value; break;
            }
        }
    }

    internal void Save()
    {
        Directory.CreateDirectory(directory);
        string temporary = Path.Combine(directory, Guid.NewGuid().ToString("N") + ".tmp");
        try {
            File.WriteAllLines(temporary, new[] {
                "destination=" + (Remember ? Destination : 0), "profile=" + Profile, "auto=" + (Auto ? "1" : "0"), "delay=" + Delay,
                "remember=" + (Remember ? "1" : "0"),
                "closeCodex=" + (CloseCodex ? "1" : "0"), "closeBrave=" + (CloseBrave ? "1" : "0"),
                "closeChrome=" + (CloseChrome ? "1" : "0"), "closeOthers=" + (CloseOthers ? "1" : "0"),
                "newest=" + (NewestFirst ? "1" : "0"), "tab=" + (Remember ? Tab : "Play"),
                "session=" + (Remember ? Session : "")
            });
            if (File.Exists(SettingsPath)) File.Replace(temporary, SettingsPath, null);
            else File.Move(temporary, SettingsPath);
        } finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}
