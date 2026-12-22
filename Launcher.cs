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
    internal static string VodkaFolder = RuntimeLocation.Resolve();
    internal static string AppFolder { get { return RuntimeLocation.AppFolder(VodkaFolder); } }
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
        string root = AppFolder;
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
                if (!EnsureSetup()) return 0;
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

    private static bool EnsureSetup()
    {
        string appRoot = AppFolder;
        bool runtime = File.Exists(Path.Combine(appRoot, "vodka.exe")) &&
                       File.Exists(Path.Combine(VodkaFolder, "Start VODKA.cmd"));
        if (runtime && !RuntimeLocation.IsSupportedRunner(Path.Combine(appRoot,"vodka.exe"))) {
            var fallback = System.Windows.MessageBox.Show(
                "The configured runtime is a different VODKA build. Install 0.7.5 separately using your existing game?",
                "Fun " + FunBuild.Version, System.Windows.MessageBoxButton.YesNo);
            return fallback == System.Windows.MessageBoxResult.Yes && InstallSeparate(null);
        }
        bool native = runtime && HasStoryMod(appRoot);
        bool connected = File.Exists(Path.Combine(VodkaFolder, "app-root.txt"));
        bool graphics = runtime && (connected || File.Exists(Path.Combine(appRoot, "fun-graphics-0.7.5.ready")));
        if (native && graphics) return true;
        var answer = System.Windows.MessageBox.Show(
            runtime ? "Install Fun Story Mode and its dependencies in the configured VODKA runtime? Setup can upgrade a previous Fun preview."
                    : "Set up Fun? Select vodka.exe to use your installed VODKA, or game_scarlett_master.exe to install a separate runtime.",
            "Fun " + FunBuild.Version, System.Windows.MessageBoxButton.YesNo, System.Windows.MessageBoxImage.Question);
        if (answer != System.Windows.MessageBoxResult.Yes) return false;
        if (!runtime) {
            var choose = new Microsoft.Win32.OpenFileDialog {
                Title = "Choose your installed VODKA or game",
                Filter = "VODKA or game executable|vodka.exe;game_scarlett_master.exe"
            };
            if (choose.ShowDialog() != true) return false;
            if (String.Equals(Path.GetFileName(choose.FileName), "vodka.exe", StringComparison.OrdinalIgnoreCase)) {
                if (RuntimeLocation.IsSupportedRunner(choose.FileName)) {
                    if (!RunSetupScript("Connect-Vodka.ps1", "-VodkaExe", choose.FileName)) return false;
                    VodkaFolder = RuntimeLocation.Resolve();
                } else {
                    var fallback = System.Windows.MessageBox.Show(
                        "This VODKA executable differs from the tested 0.7.5 release. Install 0.7.5 separately and select your existing game?",
                        "Fun " + FunBuild.Version, System.Windows.MessageBoxButton.YesNo);
                    if (fallback != System.Windows.MessageBoxResult.Yes) return false;
                    if (!InstallSeparate(null)) return false;
                }
            } else if (!InstallSeparate(choose.FileName)) return false;
        }
        else
        {
            if (!native) {
                if (connected) RunSetupScript("Install-Native.ps1", "-AppRoot", appRoot, "-KeepStarter");
                else RunSetupScript("Install-Native.ps1", "-AppRoot", appRoot);
            }
            if (!graphics) RunSetupScript("Install-Graphics.ps1", "-AppRoot", appRoot);
        }
        if (!HasStoryMod(AppFolder) || (!File.Exists(Path.Combine(VodkaFolder, "app-root.txt")) &&
            !File.Exists(Path.Combine(AppFolder, "fun-graphics-0.7.5.ready"))))
            throw new InvalidDataException("Setup finished with missing components. Extract the complete release and run Fun again.");
        return true;
    }

    private static bool HasStoryMod(string appRoot)
    {
        string package = AppDomain.CurrentDomain.BaseDirectory;
        if (File.Exists(Path.Combine(appRoot, @"plugins\FunStarter.asi")) ||
            !File.Exists(Path.Combine(package, "DoorBreach.exe"))) return false;
        foreach (string file in new[] { @"plugins\Fun.asi", @"plugins\DoorBreach.asi", @"plugins\FunArrival.asi",
            @"plugins\RouteTrial.asi", @"scripts\FunGarage.luau", "vise.ini" })
        {
            string installed = Path.Combine(appRoot, file), bundled = Path.Combine(package, "payload", file);
            if (!File.Exists(installed) || !File.Exists(bundled)) return false;
            using (var hash = System.Security.Cryptography.SHA256.Create())
            using (var a = File.OpenRead(installed))
            using (var b = File.OpenRead(bundled))
                if (!String.Equals(Convert.ToBase64String(hash.ComputeHash(a)), Convert.ToBase64String(hash.ComputeHash(b)), StringComparison.Ordinal)) return false;
        }
        foreach (string file in new[] { "xinput1_4.dll", "vise_core.dll", @"profiles\1.0.2.1.json",
            @"profiles\natives.1.0.2.1.json", @"plugins\vise-luau.asi" })
            if (!File.Exists(Path.Combine(appRoot, file))) return false;
        return true;
    }

    private static bool InstallSeparate(string game)
    {
        string destination = VodkaFolder;
        if (Directory.Exists(destination)) {
            string basePath = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"Fun\VODKA-0.7.5");
            destination=basePath;
            for(int i=2; Directory.Exists(destination); ++i) destination=basePath+"-"+i;
        }
        bool installed = game == null ? RunSetupScript("Setup-Runtime.ps1","-InstallRoot",destination)
                                      : RunSetupScript("Setup-Runtime.ps1","-InstallRoot",destination,"-GameExe",game);
        if (!installed) return false;
        VodkaFolder=destination;
        if (!HasStoryMod(AppFolder) || !File.Exists(Path.Combine(AppFolder,"fun-graphics-0.7.5.ready")))
            throw new InvalidDataException("Setup did not finish installing the runtime and story plugins.");
        return true;
    }

    private static bool RunSetupScript(string name, params string[] arguments)
    {
        string script = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, name);
        if (!File.Exists(script)) throw new FileNotFoundException("Extract the complete Fun release first.", script);
        var start = new ProcessStartInfo
        {
            FileName = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"),
            Arguments = "-NoProfile -ExecutionPolicy Bypass -File \"" + script + "\" " +
                        String.Join(" ", Array.ConvertAll(arguments, argument => "\"" + argument + "\"")),
            UseShellExecute = true,
            WorkingDirectory = AppDomain.CurrentDomain.BaseDirectory
        };
        using (var process = Process.Start(start))
        {
            if (process == null) throw new InvalidOperationException("Could not start setup.");
            process.WaitForExit();
            if (process.ExitCode == 2) return false;
            if (process.ExitCode != 0) throw new InvalidOperationException("Setup did not finish. Check the setup output and try again.");
            return true;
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
        if(TrialMenu.Action!=null && !File.Exists(Path.Combine(AppFolder,@"plugins\RouteTrial.asi")))
            throw new FileNotFoundException("RouteTrial.asi is required for the route benchmark.");
        DrivingProfile = LaunchProfile(choice, options.Destination);
        if (TrialMenu.Action == null && options.Destination != 0 &&
            !File.Exists(Path.Combine(AppFolder, @"plugins\FunArrival.asi")))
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
            string directory = AppDomain.CurrentDomain.BaseDirectory;
            explorer.ShellExecute(Path.Combine(directory, "DoorBreach.exe"), "--fun " +
                owner.ToString(CultureInfo.InvariantCulture), directory, "open", 0);
        }
        Console.WriteLine("Uruchomiono VODKĘ 0.7.5.");
        return 0;
    }

    private static int WaitForGameProcess(int session, DateTime requestedAt)
    {
        string expected = Path.Combine(AppFolder, "vodka.exe");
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
