using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using System.Threading;

internal static class InstallationSearch
{
    internal const string Runner = "vodka.exe";
    internal const string Game = "game_scarlett_master.exe";
    internal static readonly StringComparer Names = StringComparer.OrdinalIgnoreCase;

    internal static bool Matches(string file, string name)
    {
        return !String.IsNullOrEmpty(file) && Names.Equals(Path.GetFileName(file),name) && File.Exists(file);
    }

    private static bool Unavailable(Exception error)
    {
        return error is IOException || error is UnauthorizedAccessException || error is SecurityException ||
               error is ArgumentException || error is NotSupportedException;
    }

    internal static List<string> LocalDrives()
    {
        var result = new List<string>();
        foreach (var drive in DriveInfo.GetDrives()) {
            try {
                if ((drive.DriveType==DriveType.Fixed || drive.DriveType==DriveType.Removable) && drive.IsReady)
                    result.Add(drive.RootDirectory.FullName);
            } catch (Exception e) { if (!Unavailable(e)) throw; }
        }
        return result;
    }

    internal static List<string> PriorityFolders(IEnumerable<string> drives, string configuredRoot)
    {
        var result = new List<string>();
        if (!String.IsNullOrEmpty(configuredRoot)) {
            result.Add(configuredRoot);
            try { result.Add(RuntimeLocation.AppFolder(configuredRoot)); }
            catch(Exception e) { if (!Unavailable(e)) throw; }
        }
        AddShortcutFolders(result);
        result.Add(AppDomain.CurrentDomain.BaseDirectory);
        result.Add(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory));
        result.Add(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments));
        string profile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        if (profile.Length>0) result.Add(Path.Combine(profile,"Downloads"));
        foreach (var drive in drives)
            foreach (string sub in new[]{"Games","GTA6",@"GTA6\game","XboxGames",@"SteamLibrary\steamapps\common"})
                result.Add(Path.Combine(drive,sub));
        return result;
    }

    // Desktop links often point at a starter outside the Windows Search index.
    // Only read their targets. Resolve the actual files through the same scan.
    private static void AddShortcutFolders(List<string> result)
    {
        object shell=null;
        try {
            Type shellType=Type.GetTypeFromProgID("WScript.Shell");
            if(shellType==null) return;
            shell=Activator.CreateInstance(shellType);
            foreach(var location in new[]{Environment.SpecialFolder.DesktopDirectory,Environment.SpecialFolder.CommonDesktopDirectory}) {
                string desktop=Environment.GetFolderPath(location);
                if(!Directory.Exists(desktop)) continue;
                foreach(string file in Directory.EnumerateFiles(desktop,"*.lnk")) {
                    object link=null;
                    try {
                        link=((dynamic)shell).CreateShortcut(file);
                        string target=((dynamic)link).TargetPath;
                        if(String.IsNullOrEmpty(target) || target.Length<3 || target[1]!=':' || target[2]!='\\') continue;
                        var name=Path.GetFileName(target);
                        var dir=Path.GetDirectoryName(target);
                        if(Names.Equals(name,Runner) || Names.Equals(name,Game)) result.Add(dir);
                        else if(Names.Equals(name,"Start VODKA.cmd")) { result.Add(Path.Combine(dir,"app")); result.Add(dir); }
                    } catch(Exception e) { if(!Unavailable(e) && !(e is COMException)) throw; }
                    finally { if(link!=null && Marshal.IsComObject(link)) Marshal.ReleaseComObject(link); }
                }
            }
        } catch(Exception e) { if(!Unavailable(e) && !(e is COMException) && !(e is Microsoft.CSharp.RuntimeBinder.RuntimeBinderException)) throw; }
        finally { if(shell!=null && Marshal.IsComObject(shell)) Marshal.ReleaseComObject(shell); }
    }

    // Enumerate once per directory. The shallow pass yields likely installations early;
    // the second pass reaches arbitrary locations on the same local disks.
    internal static void Find(IEnumerable<string> priority, IEnumerable<string> drives, CancellationToken stop,
                              Action<string> found, Action<string> progress)
    {
        var visited = new HashSet<string>(Names);
        var emitted = new HashSet<string>(Names);
        var frontier = new Queue<KeyValuePair<string,int>>();
        var deferred = new Queue<string>();
        var timer = Stopwatch.StartNew();
        var windows = Environment.GetFolderPath(Environment.SpecialFolder.Windows);
        var temp = Path.GetTempPath().TrimEnd(Path.DirectorySeparatorChar);
        foreach (var path in priority) frontier.Enqueue(new KeyValuePair<string,int>(path,3));
        bool wide=false;
        while (!stop.IsCancellationRequested) {
            if (frontier.Count==0) {
                if(wide) break;
                wide=true;
                foreach(var path in drives) frontier.Enqueue(new KeyValuePair<string,int>(path,-1));
                while(deferred.Count!=0) frontier.Enqueue(new KeyValuePair<string,int>(deferred.Dequeue(),-1));
                if(frontier.Count==0) break;
            }
            var next = frontier.Dequeue();
            if (String.IsNullOrWhiteSpace(next.Key)) continue;
            try {
                var dir = new DirectoryInfo(next.Key);
                var full = dir.FullName.TrimEnd(Path.DirectorySeparatorChar);
                if (!visited.Add(full) || Names.Equals(full,windows) || Names.Equals(full,temp) ||
                    !dir.Exists || (dir.Attributes & FileAttributes.ReparsePoint)!=0) continue;
                if (timer.ElapsedMilliseconds>=450) { progress(dir.FullName); timer.Restart(); }
                foreach (var entry in dir.EnumerateFileSystemInfos()) {
                    if (stop.IsCancellationRequested) return;
                    if ((entry.Attributes & FileAttributes.ReparsePoint)!=0) continue;
                    if ((entry.Attributes & FileAttributes.Directory)!=0) {
                        if (Names.Equals(entry.Name,"$Recycle.Bin") || Names.Equals(entry.Name,"System Volume Information")) continue;
                        if (next.Value==0) deferred.Enqueue(entry.FullName);
                        else frontier.Enqueue(new KeyValuePair<string,int>(entry.FullName,next.Value<0 ? -1 : next.Value-1));
                    } else if (Names.Equals(entry.Name,Runner) || Names.Equals(entry.Name,Game)) {
                        if (emitted.Add(entry.FullName)) found(entry.FullName);
                        if (Names.Equals(entry.Name,Runner)) {
                            string linked=LinkedGame(dir);
                            if (linked!=null && emitted.Add(linked)) found(linked);
                        }
                    }
                }
            } catch (Exception e) { if (!Unavailable(e)) throw; }
        }
    }

    private static string LinkedGame(DirectoryInfo folder)
    {
        var parent = Names.Equals(folder.Name,"app") ? folder.Parent : null;
        foreach (var dir in new[]{folder,parent}) {
            if (dir==null) continue;
            try {
                var pointer = new FileInfo(Path.Combine(dir.FullName,"game-path.txt"));
                if (!pointer.Exists || pointer.Length>8192 || (pointer.Attributes & FileAttributes.ReparsePoint)!=0) continue;
                string path=File.ReadAllText(pointer.FullName).Trim().Trim('"');
                if (path.Length<3 || path[1]!=':' || (path[2]!='\\' && path[2]!='/')) continue;
                if (Matches(path,Game)) return Path.GetFullPath(path);
            } catch (Exception e) { if (!Unavailable(e)) throw; }
        }
        return null;
    }
}
