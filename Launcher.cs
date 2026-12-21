using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Threading;

internal static class Launcher
{
    internal static readonly string VodkaFolder = Environment.GetEnvironmentVariable("FUN_VODKA_ROOT") ?? Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "vodka");
    private const long RequiredBytes = 21L * 1024 * 1024 * 1024;
    private static readonly string Reporter = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "DriveReport.exe");
    private static string[] DrivingProfile;
    internal const char DefaultProfile = '3';

    // One choice per launch. Do not mix the XeSS swap chain with Streamline MFG.
    internal static string[] Profile(char choice)
    {
        if ("DXM34RAWS".IndexOf(choice) < 0) throw new ArgumentException("Nieznany profil");
        bool xe = choice == 'X', mfg = choice == 'M' || choice == '3' || choice == '4';
        string mult = choice == '3' || choice == '4' ? choice.ToString() : "2";
        string root = Path.Combine(VodkaFolder,"app");
        string generator = xe ? "xess" : (mfg ? "dlss" : "fsr");
        return new[] {
            "GTAVIPROFILE=" + choice,
            "LARP_THIN_PRIORITY=" + (choice == 'R' ? "normal-unthrottled" : choice == 'A' ? "above" : "demand"),
            "LARP_SUBRENDER_WORKERS=" + (choice == 'W' ? "8" : "6"),
            "LARP_THIN_THREADS=" + (choice == 'W' ? "4" : "6"),
            "LARP_IN_WORLD_PIPELINE_WORKERS=2",
            "LARP_DSTORAGE_PRIORITY=" + (choice == 'S' ? "" : "match"),
            "LARP_ADAPTIVE_MIP_LIMITS=" + (choice == 'S' ? "0" : "1"),
            "LARP_LAZY_PIPELINES=0",
            "LARP_THIN_TRACE_MS=20",
            "LARP_HITCH_MS=65",
            "LARP_TEXTURE_DETAIL=full",
            "LARP_TRAFFIC_DENSITY=0.65",
            "LARP_CROWD_DENSITY=1.0",
            "LARP_FRAME_GENERATION=" + mult + "x",
            "LARP_FRAME_GENERATOR=" + generator,
            "LARP_XESS_PATH=" + Path.Combine(root,"xess"),
            "LARP_XESS_FG=" + (xe ? "2" : "0"),
            "LARP_STREAMLINE_DIR=" + Path.Combine(root,"streamline"),
            "LARP_DLSS_INT8=off",
            "LARP_DLSS_INT8_FG=0",
            "LARP_MFG_STREAMLINE_MOST=",
            "LARP_MFG_UNLOCKER=" + (mfg ? Path.Combine(root,@"mfg\MFGUnlocker.dll") : "")
        };
    }


    internal static string GameArguments(string launcher, string reporter, string[] profile)
    {
        var command = new StringBuilder("/d /s /c \"");
        foreach (string setting in profile)
            command.Append("set \"").Append(setting).Append("\"&&");
        if(TrialMenu.Action!=null) {
            if(TrialMenu.Action!="new" && !TrialMenu.ValidId(TrialMenu.Action)) throw new InvalidDataException();
            return command.Append("\"").Append(reporter).Append("\" --bench ").Append(TrialMenu.Action).Append(" || pause\"").ToString();
        }
        // CALL returns after the game's OS handles have closed, including
        // its redirected logs. No telemetry process runs alongside the game.
        return command.Append("call \"").Append(launcher).Append("\" & \"").Append(reporter).Append("\"\"").ToString();
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct PerformanceInformation
    {
        public uint Size;
        public UIntPtr CommitTotal, CommitLimit, CommitPeak;
        public UIntPtr PhysicalTotal, PhysicalAvailable, SystemCache;
        public UIntPtr KernelTotal, KernelPaged, KernelNonpaged, PageSize;
        public uint HandleCount, ProcessCount, ThreadCount;
    }

    [DllImport("psapi.dll", SetLastError = true)]
    private static extern bool GetPerformanceInfo(out PerformanceInformation data, uint size);

    [STAThread]
    private static int Main(string[] args)
    {
        bool check = args.Length == 1 && args[0] == "--check";
        using (var launchLock = new Mutex(false, @"Local\GTA Launcher Startup"))
        {
            bool ownsLock = false;
            try
            {
                try { ownsLock = launchLock.WaitOne(0); }
                catch (AbandonedMutexException) { ownsLock = true; }
                if (!ownsLock)
                    throw new InvalidOperationException("Fun is already open or preparing another launch.");
                if (args.Length != 0 && !check) throw new ArgumentException("Supported option: --check");
                if (check) return Run(DefaultProfile, true, Console.WriteLine, new LaunchPreferences(""));
                var app = new System.Windows.Application();
                LaunchWindow view = null;
                view = new LaunchWindow(delegate(char profile, Action<string> status) { Run(profile, false, status, view.Options); });
                app.Run(view.Window);
                return view.ExitCode;
            }
            catch (Exception error)
            {
                if (check) Console.Error.WriteLine(error.Message);
                else System.Windows.MessageBox.Show(error.Message, "Fun " + FunBuild.Version,
                    System.Windows.MessageBoxButton.OK, System.Windows.MessageBoxImage.Warning);
                return 1;
            }
            finally
            {
                if (ownsLock) launchLock.ReleaseMutex();
            }
        }
    }

    internal static string[] LaunchProfile(char choice, int destination)
    {
        if (destination < 0 || destination >= LaunchPreferences.Places.Length)
            throw new ArgumentOutOfRangeException("destination");
        string[] profile = Profile(choice);
        Array.Resize(ref profile, profile.Length + 1);
        profile[profile.Length - 1] = "FUN_ARRIVAL=" + (TrialMenu.Action == null && destination != 0
            ? destination.ToString(CultureInfo.InvariantCulture) : "");
        return profile;
    }

    private static int Run(char choice, bool check, Action<string> status, LaunchPreferences options)
    {
        if (!check && !new WindowsPrincipal(WindowsIdentity.GetCurrent()).IsInRole(WindowsBuiltInRole.Administrator))
            throw new InvalidOperationException("Windows administrator approval is required to prepare the game.");

        string launcher = Path.Combine(VodkaFolder, "Start VODKA.cmd");
        if (!File.Exists(Reporter)) throw new FileNotFoundException("DriveReport.exe is missing.", Reporter);
        if (!File.Exists(launcher))
            throw new FileNotFoundException("Start VODKA.cmd is missing.", launcher);
        if(!check && choice=='\0' && TrialMenu.Action!=null && TrialMenu.Action.StartsWith("end ")) {
            dynamic shell=GetDesktopShell();
            shell.ShellExecute(Reporter,"--"+TrialMenu.Action,Path.GetDirectoryName(Reporter),"open",1);
            return 0;
        }
        if (choice == '\0') return 0;
        if(TrialMenu.Action!=null && !File.Exists(Path.Combine(VodkaFolder,@"app\plugins\RouteTrial.asi")))
            throw new FileNotFoundException("RouteTrial.asi is required for the route benchmark.");
        DrivingProfile = LaunchProfile(choice, options.Destination);
        if (TrialMenu.Action == null && options.Destination != 0 &&
            !File.Exists(Path.Combine(VodkaFolder, @"app\plugins\FunArrival.asi")))
            throw new FileNotFoundException("FunArrival.asi is missing. Choose Continue from save or restore the location plugin.");
        Console.WriteLine("  " + DrivingProfile[0] + "   " + DrivingProfile[1] + "   " +
            Array.Find(DrivingProfile, s => s.StartsWith("LARP_FRAME_GENERATOR=")) + "   " +
            Array.Find(DrivingProfile, s => s.StartsWith("LARP_FRAME_GENERATION=")));
        status("Preparing Windows and releasing memory…");
        dynamic explorer = GetDesktopShell();
        if (RunPreparation(check,options) != 0)
            throw new InvalidOperationException("Windows preparation stopped. Check that the game is closed and the VODKA files are available.");

        if (check)
        {
            Console.WriteLine("Profil jazdy: " + string.Join(", ", DrivingProfile));
            HasEnoughMemory();
            Console.WriteLine("Test obu etapów zakończony. Procesy i gra pozostały bez zmian.");
            return 0;
        }

        status("Checking available RAM and commit headroom…");
        if (!HasEnoughMemory())
            throw new InvalidOperationException("The game needs 21 GiB of available RAM and commit headroom after preparation.");
        Thread.Sleep(750);
        if (!HasEnoughMemory())
            throw new InvalidOperationException("Available memory fell below 21 GiB during the second check.");

        status("Starting VODKA…");
        int session = Process.GetCurrentProcess().SessionId;
        DateTime requestedAt = DateTime.UtcNow;
        Console.WriteLine("Profil jazdy: 1080p Native, limit 60 FPS. Przygotowanie grafiki przy starcie może potrwać dłużej.");
        explorer.ShellExecute(Path.Combine(Environment.SystemDirectory, "cmd.exe"),
            GameArguments(launcher, Reporter, DrivingProfile), VodkaFolder, "open", 1);
        int owner = WaitForGameProcess(session, requestedAt);
        if (owner <= 0)
            throw new InvalidOperationException("VODKA did not confirm startup. Check the game console for details.");
        if (TrialMenu.Action == null)
        {
            string dir = AppDomain.CurrentDomain.BaseDirectory;
            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            if (string.Equals(dir.TrimEnd(Path.DirectorySeparatorChar), desktop, StringComparison.OrdinalIgnoreCase))
                dir = Path.Combine(desktop, "gtv-6.1");
            string controller = Path.Combine(dir, "DoorBreach.exe");
            string plugin = Path.Combine(VodkaFolder, @"app\plugins\Fun.asi");
            if (File.Exists(controller) && File.Exists(plugin))
            {
                try { explorer.ShellExecute(controller, "--fun " + owner, dir, "open", 0); }
                catch (Exception e) { Console.WriteLine("Fun: " + e.Message); }
            }
        }
        Console.WriteLine("Uruchomiono VODKĘ 0.7.5.");
        return 0;
    }

    private static int WaitForGameProcess(int session, DateTime requestedAt)
    {
        string expected = Path.Combine(VodkaFolder, @"app\vodka.exe");
        var timer = Stopwatch.StartNew();
        while (timer.Elapsed < TimeSpan.FromSeconds(TrialMenu.Action==null?15:45))
        {
            int found = 0;
            foreach (var process in Process.GetProcessesByName("vodka"))
            {
                using (process)
                {
                    try
                    {
                        if (process.SessionId == session && process.StartTime.ToUniversalTime() >= requestedAt &&
                            string.Equals(process.MainModule.FileName, expected, StringComparison.OrdinalIgnoreCase))
                            found = process.Id;
                    }
                    catch (InvalidOperationException) { }
                    catch (System.ComponentModel.Win32Exception) { }
                }
            }
            if (found != 0) return found;
            Thread.Sleep(250);
        }
        return 0;
    }

    private static dynamic GetDesktopShell()
    {
        dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("Shell.Application", true));
        dynamic windows = shell.Windows();
        object location = Missing.Value;
        object root = Missing.Value;
        int desktopHandle;
        dynamic desktop = windows.FindWindowSW(ref location, ref root, 8, out desktopHandle, 1);
        if (desktop == null || desktopHandle == 0)
            throw new InvalidOperationException("Nie znaleziono pulpitu w Eksploratorze Windows.");
        return desktop.Document.Application;
    }

    private static int RunPreparation(bool check, LaunchPreferences options)
    {
        const string command = "& ([scriptblock]::Create([Console]::In.ReadToEnd()))";
        var start = new ProcessStartInfo
        {
            FileName = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"),
            Arguments = "-NoProfile -NonInteractive -Command \"" + command + "\"",
            UseShellExecute = false,
            RedirectStandardInput = true,
            CreateNoWindow = true
        };
        start.EnvironmentVariables["FUN_VODKA_ROOT"] = VodkaFolder;
        start.EnvironmentVariables["PSModulePath"] =
            Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\Modules");
        start.EnvironmentVariables["GTAVIPROFILE"] = DrivingProfile[0].Split('=')[1];
        start.EnvironmentVariables["FUN_LAUNCHER_EXE"] = Path.GetFileName(typeof(Launcher).Assembly.Location);
        start.EnvironmentVariables["FUN_CLOSE_CODEX"] = options.CloseCodex ? "1" : "0";
        start.EnvironmentVariables["FUN_CLOSE_BRAVE"] = options.CloseBrave ? "1" : "0";
        start.EnvironmentVariables["FUN_CLOSE_CHROME"] = options.CloseChrome ? "1" : "0";
        start.EnvironmentVariables["FUN_CLOSE_OTHERS"] = options.CloseOthers ? "1" : "0";
        using (var stream = typeof(Launcher).Assembly.GetManifestResourceStream("Launcher.ps1"))
        using (var reader = new StreamReader(stream))
        using (var child = Process.Start(start))
        {
            child.StandardInput.WriteLine("$GtaDryRun = " + (check ? "$true" : "$false"));
            child.StandardInput.Write(reader.ReadToEnd());
            child.StandardInput.Close();
            child.WaitForExit();
            return child.ExitCode;
        }
    }

    internal static void AvailableMemory(out ulong physical, out ulong commit)
    {
        PerformanceInformation memory;
        if (!GetPerformanceInfo(out memory, (uint)Marshal.SizeOf(typeof(PerformanceInformation))))
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());

        ulong bytesPerPage = memory.PageSize.ToUInt64();
        physical = memory.PhysicalAvailable.ToUInt64() * bytesPerPage;
        ulong commitLimit = memory.CommitLimit.ToUInt64();
        ulong committed = memory.CommitTotal.ToUInt64();
        commit = (commitLimit > committed ? commitLimit - committed : 0) * bytesPerPage;
    }

    private static bool HasEnoughMemory()
    {
        ulong physical, commit;
        AvailableMemory(out physical, out commit);
        Console.WriteLine("Dostępny RAM: {0} GiB. Zapas przydziału pamięci: {1} GiB. Próg: 21 GiB.",
            AsGiB(physical), AsGiB(commit));
        return physical >= RequiredBytes && commit >= RequiredBytes;
    }

    private static string AsGiB(ulong bytes)
    {
        return (bytes / (1024d * 1024d * 1024d)).ToString("N2", CultureInfo.GetCultureInfo("pl-PL"));
    }
}
