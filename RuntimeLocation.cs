using System;
using System.IO;

internal static class RuntimeLocation {
    internal static bool IsSupportedRunner(string file) {
        if (!File.Exists(file)) return false;
        using (var stream = File.OpenRead(file))
        using (var hash = System.Security.Cryptography.SHA256.Create())
            return BitConverter.ToString(hash.ComputeHash(stream)).Replace("-", "") ==
                "515E2AF1BBC04FD883DA3E09D1CADDBEEA08D98D00512F2847443D778A55262D";
    }
    internal static string AppFolder(string root) {
        string pointer = Path.Combine(root, "app-root.txt");
        return File.Exists(pointer) ? Path.GetFullPath(File.ReadAllText(pointer).Trim()) : Path.Combine(root, "app");
    }
    internal static string Resolve() {
        string env = Environment.GetEnvironmentVariable("FUN_VODKA_ROOT");
        string config = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Fun\runtime-root.txt");
        if (!String.IsNullOrWhiteSpace(env)) {
            string requested = Path.GetFullPath(env);
            if (!File.Exists(config) ||
                (File.Exists(Path.Combine(requested,"Start VODKA.cmd")) && IsSupportedRunner(Path.Combine(AppFolder(requested),"vodka.exe"))))
                return requested;
        }
        if (File.Exists(config)) {
            string value = File.ReadAllText(config).Trim();
            if (!String.IsNullOrWhiteSpace(value)) return Path.GetFullPath(value);
        }
        return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Fun\VODKA-0.7.5");
    }
}
