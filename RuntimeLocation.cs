using System;
using System.IO;

internal static class RuntimeLocation {
    internal static string Resolve() {
        string env = Environment.GetEnvironmentVariable("FUN_VODKA_ROOT");
        if (!String.IsNullOrWhiteSpace(env)) return Path.GetFullPath(env);
        string config = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Fun\runtime-root.txt");
        if (File.Exists(config)) {
            string value = File.ReadAllText(config).Trim();
            if (!String.IsNullOrWhiteSpace(value)) return Path.GetFullPath(value);
        }
        return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Fun\VODKA-0.7.5");
    }
}
