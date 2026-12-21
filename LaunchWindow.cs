using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

internal sealed class LaunchWindow
{
    internal readonly Window Window;
    internal int ExitCode { get; private set; }
    private readonly Action<char,Action<string>> run;
    private readonly string preferenceDirectory, reportDirectory;
    private LaunchPreferences prefs;
    internal LaunchPreferences Options { get { return prefs; } }
    private bool checkingHeap;
    private struct NavigationEntry {
        internal string Page;
        internal bool RouteProfiles;
        internal char Highlight;
    }
    private readonly Stack<NavigationEntry> history = new Stack<NavigationEntry>();
    private readonly Dictionary<char,ListBoxItem> items = new Dictionary<char,ListBoxItem>();
    private readonly DispatcherTimer timer = new DispatcherTimer();
    private readonly Stopwatch countdown = new Stopwatch();
    private string page, series, routePlan, reportId;
    private string[] sessions = new string[0];
    private bool ready, changing, editingRoute, baseline, busy, refreshingList;
    private bool fullReport;
    private char selected, routeChoice, next, browsedProfile, browsedRouteProfile;
    private int displayedSecond = -1;
    private DateTime nextMemory;

    internal LaunchWindow(Action<char,Action<string>> launch)
        : this(launch, Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Fun"),
               Path.GetDirectoryName(TrialMenu.Root)) { }

    internal LaunchWindow(Action<char,Action<string>> launch, string preferences, string reports)
    {
        run = launch;
        preferenceDirectory = preferences;
        reportDirectory = reports;
        prefs = new LaunchPreferences(preferences);
        var assembly = typeof(LaunchWindow).Assembly;
        using (var stream = assembly.GetManifestResourceStream("Fun.Window"))
            Window = (Window)XamlReader.Load(stream);
        Window.Title = "Fun " + FunBuild.Version;
        var fontUri = new Uri("pack://application:,,,/" + assembly.GetName().Name + ";component/", UriKind.Absolute);
        Window.FontFamily = new FontFamily(fontUri, "./fonts/#Gidole");
        using (var stream = assembly.GetManifestResourceStream("Fun.Icon"))
            Window.Icon = BitmapFrame.Create(stream, BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
        using (var stream = assembly.GetManifestResourceStream("Fun.Coast"))
            UI<Image>("Coast").Source = BitmapFrame.Create(stream, BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
        var area = SystemParameters.WorkArea;
        Window.Width = Math.Min(Window.Width,area.Width); Window.Height = Math.Min(Window.Height,area.Height);
        Window.MinWidth = Math.Min(650,area.Width); Window.MinHeight = Math.Min(440,area.Height);

        string loadError = null;
        try { prefs.Load(); }
        catch (IOException e) { loadError = e.Message; }
        catch (UnauthorizedAccessException e) { loadError = e.Message; }
        selected = prefs.Profile;
        foreach (char key in LaunchPreferences.ProfileKeys) {
            var row = new ListBoxItem { Tag=key, Content=Title(key) };
            items.Add(key,row); UI<ListBox>("Profiles").Items.Add(row);
            UI<ComboBox>("Defaults").Items.Add(new ComboBoxItem { Tag=key, Content=Title(key) });
        }
        foreach (int delay in LaunchPreferences.Delays)
            UI<ComboBox>("Delay").Items.Add(new ComboBoxItem { Tag=delay, Content=delay+" seconds" });
        bool arrivalInstalled = File.Exists(Path.Combine(Launcher.VodkaFolder, @"app\plugins\FunArrival.asi"));
        foreach (string field in new[]{"PlayLocation","SettingsLocation"}) {
            var picker=UI<ComboBox>(field);
            picker.ItemsSource=arrivalInstalled ? LaunchPreferences.Places : new[]{LaunchPreferences.Places[0]};
            picker.IsEnabled=arrivalInstalled;
            picker.SelectionChanged += delegate {
                if (!ready || changing || picker.SelectedIndex<0) return;
                prefs.Destination=picker.SelectedIndex;
                UpdateSettings();
            };
        }
        bool routeInstalled = File.Exists(Path.Combine(Launcher.VodkaFolder, @"app\plugins\RouteTrial.asi"));
        UI<Button>("RouteStart").IsEnabled=routeInstalled;
        UI<Button>("RouteProfile").IsEnabled=routeInstalled;
        if (!routeInstalled) UI<TextBlock>("RouteSummary").Text="RouteTrial.asi is required for route benchmarks and is not included in this preview.";
        Click("CheckHeap",CheckHeap);
        foreach(string name in new[]{"CloseCodex","CloseBrave","CloseChrome","CloseOthers"}) {
            UI<CheckBox>(name).Click += delegate {
                prefs.CloseCodex=Checked("CloseCodex");
                prefs.CloseBrave=Checked("CloseBrave");
                prefs.CloseChrome=Checked("CloseChrome");
                prefs.CloseOthers=Checked("CloseOthers");
                Save(null);
            };
        }

        UI<TabControl>("Pages").SelectionChanged += delegate(object sender,SelectionChangedEventArgs e) {
            if (ready && !changing && e.OriginalSource == sender) {
                var tab = (TabItem)UI<TabControl>("Pages").SelectedItem;
                SwitchPage((string)tab.Header, true);
            }
        };
        Click("Back", Back);
        Click("Launch", delegate { Begin(false,false); });
        Click("OpenProfiles", delegate { OpenProfiles(false); });
        Click("UseProfile", UseProfile);
        Click("SaveDefault", delegate {
            prefs.Profile = Highlighted(); UpdateSettings(); Save("Startup default set to "+Title(prefs.Profile)+".");
        });
        UI<ListBox>("Profiles").SelectionChanged += delegate { DescribeSelection(); };
        UI<ListBox>("Profiles").MouseDoubleClick += delegate(object sender,MouseButtonEventArgs e) {
            var item=ItemsControl.ContainerFromElement(UI<ListBox>("Profiles"),e.OriginalSource as DependencyObject) as ListBoxItem;
            if(item!=null && item.IsEnabled) UseProfile();
        };
        Click("RouteProfile",delegate { OpenProfiles(true); });
        Click("RouteStart",delegate { Begin(true,false); });
        Click("EndSeries",delegate { Begin(true,true); });
        Click("Refresh",delegate { ReadSessions(true); });
        UI<CheckBox>("Compare").Click += delegate { UpdateComparison(); };
        Click("ReportMode",delegate { fullReport=!fullReport; ShowReportMode(); });
        Click("Reports",delegate { OpenFile(reportDirectory); });
        Click("OpenCsv",delegate { if(reportId!=null) OpenFile(Path.Combine(reportDirectory,reportId+".csv")); });
        Click("CopyReport",delegate {
            try { Clipboard.SetText(UI<TextBox>("ReportText").Text); Status("Report copied."); }
            catch (System.Runtime.InteropServices.ExternalException) { Status("Clipboard busy. Try again."); }
        });
        Click("Sort",delegate { prefs.NewestFirst=!prefs.NewestFirst; FilterSessions(); Save(null); });
        UI<TextBox>("Search").TextChanged += delegate { if(ready) FilterSessions(); };
        UI<ListBox>("SessionList").SelectionChanged += delegate { if(!refreshingList && ready) DisplaySession(true); };

        UI<ComboBox>("Defaults").SelectionChanged += delegate {
            if(ready && !changing) { prefs.Profile=(char)((ComboBoxItem)UI<ComboBox>("Defaults").SelectedItem).Tag; Save(null); }
        };
        UI<ComboBox>("Delay").SelectionChanged += delegate {
            if(ready && !changing) { prefs.Delay=(int)((ComboBoxItem)UI<ComboBox>("Delay").SelectedItem).Tag; Save(null); }
        };
        UI<CheckBox>("Auto").Click += delegate { prefs.Auto=Checked("Auto"); UpdateSettings(); Save(null); };
        UI<CheckBox>("Remember").Click += delegate { prefs.Remember=Checked("Remember"); Save(null); };
        UI<CheckBox>("ShowMemory").Click += delegate { prefs.ShowMemory=Checked("ShowMemory"); UpdateSettings(); Save(null); };
        Click("Reset",delegate {
            prefs = new LaunchPreferences(preferenceDirectory);
            selected=prefs.Profile;
            prefs.Tab=page; prefs.Session=reportId??"";
            UpdateSettings(); PlayLabels(); Save("Launcher defaults restored.");
        });

        Window.PreviewMouseDown += delegate { PauseAuto(); };
        Point? pointer=null;
        Window.PreviewMouseMove += delegate(object sender,MouseEventArgs e) {
            var here=e.GetPosition(Window);
            if(pointer.HasValue && (here-pointer.Value).LengthSquared>=16) PauseAuto();
            if(!pointer.HasValue || (here-pointer.Value).LengthSquared>=16) pointer=here;
        };
        Window.PreviewKeyDown += OnKey;
        Window.Deactivated += delegate { PauseAuto(); };
        Window.Closing += delegate(object sender,CancelEventArgs e) {
            e.Cancel=busy || checkingHeap;
            if(!busy && page=="Sessions") RememberSession();
        };
        Window.Closed += delegate { timer.Stop(); };
        timer.Interval=TimeSpan.FromMilliseconds(200);
        timer.Tick += delegate { Update(); };
        LoadSeries(); routeChoice=next;
        UpdateSettings(); PlayLabels();
        string initial=series!=null?"Route":prefs.Remember?prefs.Tab:"Play";
        ready=true;
        SwitchPage(initial,false);
        if(loadError!=null) Status(loadError);
        Window.ContentRendered += delegate {
            RefreshMemory();
            if(page=="Play" && prefs.Auto && series==null && Window.IsActive) ArmAuto();
            timer.Start();
        };
    }

    private T UI<T>(string name) where T:FrameworkElement { return (T)Window.FindName(name); }
    private void Click(string name, Action action) { UI<Button>(name).Click += delegate { action(); }; }
    private bool Checked(string name) { return UI<CheckBox>(name).IsChecked==true; }
    private void Status(string message) {
        UI<TextBlock>("Status").Text=message??"";
        UI<Border>("StatusBar").Visibility=string.IsNullOrEmpty(message)?Visibility.Collapsed:Visibility.Visible;
    }
    private void Save(string message) {
        try { prefs.Save(); if(message!=null) Status(message); }
        catch(IOException e) { Status("Could not save launcher settings. "+e.Message); }
        catch(UnauthorizedAccessException e) { Status("Could not save launcher settings. "+e.Message); }
    }
    private static string Title(char key) {
        switch(key) {
            case '3':return "DLSS 3×"; case 'M':return "DLSS 2×"; case '4':return "DLSS 4×";
            case 'D':return "FSR 2×"; case 'X':return "XeSS 2×"; case 'R':return "CPU normal";
            case 'A':return "CPU above normal"; case 'W':return "Extra render workers"; default:return "Default streaming";
        }
    }
    private void SwitchPage(string target,bool rememberPrevious,bool forRoute=false,char highlight='\0') {
        if(busy || page==target) return;
        PauseAuto();
        if(page=="Profiles") {
            if(editingRoute) browsedRouteProfile=Highlighted(); else browsedProfile=Highlighted();
        }
        if(rememberPrevious && page!=null) history.Push(new NavigationEntry { Page=page,
            RouteProfiles=editingRoute, Highlight=page=="Profiles"?Highlighted():'\0' });
        string previous=page;
        if(previous=="Sessions") RememberSession();
        page=target; prefs.Tab=target;
        changing=true;
        var tabs=UI<TabControl>("Pages");
        tabs.SelectedItem=tabs.Items.Cast<TabItem>().First(t=>(string)t.Header==target);
        changing=false;
        editingRoute=target=="Profiles" && forRoute;
        Status(null);
        if(target=="Profiles") {
            foreach(var pair in items) pair.Value.IsEnabled=!editingRoute || baseline || pair.Key=='D';
            if(highlight=='\0') highlight=editingRoute?browsedRouteProfile:browsedProfile;
            char key=items.ContainsKey(highlight) && items[highlight].IsEnabled?highlight:editingRoute?routeChoice:selected;
            UI<ListBox>("Profiles").SelectedItem=items[key];
            DescribeSelection();
        } else if(target=="Sessions") ReadSessions(false);
        else if(target=="Route") { char oldNext=next; string oldSeries=series; LoadSeries(); if(series!=oldSeries || next!=oldNext) routeChoice=next; RouteLabels(); }
        else if(target=="Play") PlayLabels();
        UI<Button>("Back").IsEnabled=history.Count!=0;
        if(previous!=null && prefs.Remember) Save(null);
    }
    private void Back() {
        if(history.Count==0) return;
        var previous=history.Pop();
        SwitchPage(previous.Page,false,previous.RouteProfiles,previous.Highlight);
    }
    private void OpenProfiles(bool forRoute) { SwitchPage("Profiles",true,forRoute,forRoute?routeChoice:selected); }
    private char Highlighted() {
        var item=UI<ListBox>("Profiles").SelectedItem as ListBoxItem;
        return item==null?selected:(char)item.Tag;
    }
    private void DescribeSelection() {
        if(UI<ListBox>("Profiles").SelectedItem==null) return;
        char key=Highlighted();
        var values=Launcher.Profile(key).Select(s=>s.Split(new[]{'='},2)).ToDictionary(s=>s[0],s=>s[1]);
        string gen=values["LARP_FRAME_GENERATOR"].ToUpperInvariant();
        if(gen=="XESS") gen="XeSS";
        UI<TextBlock>("ProfileTitle").Text=Title(key);
        string priority=values["LARP_THIN_PRIORITY"];
        if(priority=="normal-unthrottled") priority="normal, unthrottled";
        if(priority=="above") priority="above normal";
        UI<TextBlock>("Description").Text=gen+" frame generation at "+values["LARP_FRAME_GENERATION"].Replace("x","×")+
            ". CPU priority is "+priority+". Uses "+values["LARP_SUBRENDER_WORKERS"]+" render workers and "+
            values["LARP_THIN_THREADS"]+" thin threads."+(key=='S'?" Uses the default streaming settings.":"");
    }
    private void UseProfile() {
        char key=Highlighted();
        if(!items[key].IsEnabled) return;
        bool route=editingRoute;
        if(route) routeChoice=key; else selected=key;
        string target=route?"Route":"Play";
        if(history.Count>0 && history.Peek().Page==target) Back(); else SwitchPage(target,true);
    }
    private void UpdateSettings() {
        changing=true;
        UI<ComboBox>("Defaults").SelectedIndex=LaunchPreferences.ProfileKeys.IndexOf(prefs.Profile);
        UI<ComboBox>("Delay").SelectedIndex=Array.IndexOf(LaunchPreferences.Delays,prefs.Delay);
        UI<ComboBox>("Delay").IsEnabled=prefs.Auto;
        UI<CheckBox>("Auto").IsChecked=prefs.Auto;
        UI<CheckBox>("Remember").IsChecked=prefs.Remember;
        UI<CheckBox>("ShowMemory").IsChecked=prefs.ShowMemory;
        UI<CheckBox>("CloseCodex").IsChecked=prefs.CloseCodex;
        UI<CheckBox>("CloseBrave").IsChecked=prefs.CloseBrave;
        UI<CheckBox>("CloseChrome").IsChecked=prefs.CloseChrome;
        UI<CheckBox>("CloseOthers").IsChecked=prefs.CloseOthers;
        UI<ComboBox>("SettingsLocation").SelectedIndex=prefs.Destination;
        UI<ComboBox>("PlayLocation").SelectedIndex=prefs.Destination;
        UI<TextBlock>("Ram").Visibility=prefs.ShowMemory?Visibility.Visible:Visibility.Collapsed;
        changing=false;
    }
    private void PlayLabels() {
        UI<TextBlock>("PlayProfile").Text=Title(selected);
        ShowLaunch();
    }
    private void CheckHeap() {
        if(busy || checkingHeap) return;
        PauseAuto();
        checkingHeap=true;
        UI<Button>("CheckHeap").IsEnabled=false;
        UI<TextBlock>("HeapStatus").Text="Reading NVIDIA driver settings…";
        ThreadPool.QueueUserWorkItem(delegate {
            string result;
            try { result=ShaderHeap.Ensure(Launcher.VodkaFolder); }
            catch(Exception e) { result=e.Message; }
            Window.Dispatcher.BeginInvoke(new Action(delegate {
                checkingHeap=false;
                UI<Button>("CheckHeap").IsEnabled=true;
                UI<TextBlock>("HeapStatus").Text=result;
            }));
        });
    }
    private void LoadSeries() {
        series=TrialMenu.Load(DateTime.UtcNow)?TrialMenu.Id:null;
        baseline=series!=null && File.Exists(Path.Combine(TrialMenu.Folder(series),"wzorzec.txt"));
        string path=series==null?null:Path.Combine(TrialMenu.Folder(series),"plan.txt");
        string[] lines=path!=null && File.Exists(path)?File.ReadAllLines(path):new string[0];
        next=baseline && lines.Length>0 && lines[0].Length==1 && items.ContainsKey(lines[0][0])?lines[0][0]:'D';
        routePlan=string.Join(Environment.NewLine,lines.Skip(1).ToArray());
    }
    private void RouteLabels() {
        UI<TextBlock>("RouteSummary").Text=series==null?"Record a reference run with FSR 2× to start a three-hour series on a separate route save.":
            "This series ends at "+TrialMenu.Started.AddHours(3).ToLocalTime().ToString("HH:mm")+". Next profile: "+Title(next)+".";
        if (!File.Exists(Path.Combine(Launcher.VodkaFolder, @"app\plugins\RouteTrial.asi")))
            UI<TextBlock>("RouteSummary").Text="RouteTrial.asi is required for route benchmarks and is not included in this preview.";
        UI<TextBlock>("RouteSummary").ToolTip=string.IsNullOrEmpty(routePlan)?null:routePlan;
        UI<Button>("RouteProfile").Content="Route profile: "+Title(routeChoice);
        UI<Button>("EndSeries").Visibility=series==null?Visibility.Collapsed:Visibility.Visible;
    }
    private static DateTime SessionTime(string id) {
        DateTime time;
        return DateTime.TryParseExact(id,"yyyy-MM-dd_HH-mm-ss",CultureInfo.InvariantCulture,DateTimeStyles.None,out time)?time:DateTime.MinValue;
    }
    private void ReadSessions(bool explicitRefresh) {
        try {
            sessions=Directory.Exists(reportDirectory)?Directory.GetFiles(reportDirectory,"*.txt")
                .Select(Path.GetFileNameWithoutExtension).Where(id=>SessionTime(id)!=DateTime.MinValue)
                .OrderBy(id=>id,StringComparer.Ordinal).ToArray():new string[0];
            FilterSessions();
            if(explicitRefresh) Status("Session list refreshed.");
        } catch(IOException e) { Status(e.Message); } catch(UnauthorizedAccessException e) { Status(e.Message); }
    }
    private void FilterSessions() {
        string wanted=reportId??(prefs.Remember?prefs.Session:"");
        string query=UI<TextBox>("Search").Text.Trim();
        UI<Button>("Sort").Content=prefs.NewestFirst?"Newest first ↓":"Oldest first ↑";
        var list=UI<ListBox>("SessionList");
        refreshingList=true;
        try {
            list.Items.Clear();
            foreach(string id in prefs.NewestFirst?sessions.Reverse():(IEnumerable<string>)sessions) {
                string label=SessionTime(id).ToString("dd MMM yyyy, HH:mm:ss",CultureInfo.GetCultureInfo("en-GB"));
                if(id.IndexOf(query,StringComparison.OrdinalIgnoreCase)<0 && label.IndexOf(query,StringComparison.OrdinalIgnoreCase)<0) continue;
                var row=new ListBoxItem { Tag=id, Content=label };
                list.Items.Add(row);
                if(id==wanted) list.SelectedItem=row;
            }
            if(list.SelectedItem==null && list.Items.Count>0) list.SelectedIndex=0;
        } finally { refreshingList=false; }
        DisplaySession(false);
    }
    private void DisplaySession(bool chosen) {
        var row=UI<ListBox>("SessionList").SelectedItem as ListBoxItem;
        var report=UI<TextBox>("ReportText");
        string id=row==null?null:(string)row.Tag;
        UI<Button>("OpenCsv").IsEnabled=id!=null && File.Exists(Path.Combine(reportDirectory,id+".csv"));
        UI<Button>("CopyReport").IsEnabled=false;
        UI<Button>("ReportMode").IsEnabled=false;
        UI<CheckBox>("Compare").Visibility=Visibility.Collapsed;
        UI<TextBlock>("Comparison").Visibility=Visibility.Collapsed;
        SetOverview("");
        if(id==null) {
            UI<TextBlock>("SessionTitle").Text=sessions.Length==0?"No recorded sessions":"No matching sessions";
            report.Text=""; ShowReportMode(); return;
        }
        reportId=id;
        UI<TextBlock>("SessionTitle").Text=SessionTime(id).ToString("dddd, d MMMM yyyy 'at' HH:mm",CultureInfo.GetCultureInfo("en-GB"));
        try {
            string path=Path.Combine(reportDirectory,id+".txt");
            string contents=ReadReport(path);
            if(report.Text!=contents) { report.Text=contents; report.ScrollToHome(); }
            SetOverview(contents);
            UI<Button>("CopyReport").IsEnabled=report.Text.Length>0;
            UI<Button>("ReportMode").IsEnabled=report.Text.Length>0;
            UpdateComparison();
        } catch(IOException e) { report.Text=e.Message; } catch(UnauthorizedAccessException e) { report.Text=e.Message; }
        ShowReportMode();
        if(!UI<Button>("ReportMode").IsEnabled && report.Text.Length>0) Status(report.Text);
        if(chosen) RememberSession();
    }
    private void RememberSession() {
        if(prefs.Remember && reportId!=null && prefs.Session!=reportId) { prefs.Session=reportId; Save(null); }
    }
    private static string ReadReport(string path) {
        using(var file=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
        using(var reader=new StreamReader(file)) return reader.ReadToEnd();
    }
    private static Match FrameStats(string report) {
        return Regex.Match(report,@"(?m)^Łącznie[ \t]+(\d+)[ \t]+([\d.,]+)[ \t]+([\d.,]+)[ \t]+([\d.,]+)");
    }
    private void UpdateComparison() {
        var comparison=UI<TextBlock>("Comparison");
        var toggle=UI<CheckBox>("Compare");
        int index=Array.IndexOf(sessions,reportId);
        toggle.Visibility=index>0?Visibility.Visible:Visibility.Collapsed;
        bool show=index>0 && toggle.IsChecked==true;
        comparison.Visibility=show?Visibility.Visible:Visibility.Collapsed;
        if(!show) return;
        string previous=sessions[index-1];
        try {
            var stats=FrameStats(ReadReport(Path.Combine(reportDirectory,previous+".txt")));
            string label=SessionTime(previous).ToString("d MMM 'at' HH:mm",CultureInfo.GetCultureInfo("en-GB"));
            comparison.Text=stats.Success?label+" recorded "+stats.Groups[2].Value.Replace(',','.')+" median base FPS and "+
                stats.Groups[3].Value.Replace(',','.')+" ms P95 across "+stats.Groups[1].Value+" samples.":
                "The run on "+label+" has no aggregate frame-time data.";
        } catch(IOException e) { comparison.Text=e.Message; } catch(UnauthorizedAccessException e) { comparison.Text=e.Message; }
    }
    private void ShowReportMode() {
        bool raw=fullReport && UI<Button>("ReportMode").IsEnabled;
        UI<ScrollViewer>("Overview").Visibility=raw?Visibility.Collapsed:Visibility.Visible;
        UI<TextBox>("ReportText").Visibility=raw?Visibility.Visible:Visibility.Collapsed;
        UI<Button>("ReportMode").Content=raw?"Session overview":"Full report";
    }
    private void SetOverview(string contents) {
        var grid=UI<Grid>("Metrics");
        grid.Children.Clear(); grid.RowDefinitions.Clear();
        var stats=FrameStats(contents);
        UI<TextBlock>("Performance").Text=stats.Success?stats.Groups[2].Value.Replace(',','.')+" median base FPS":
            contents.Length==0?"":"No aggregate FPS in this report.";
        var interval=Regex.Match(contents,@"(?m)^OKNO\s+(\d\d:\d\d:\d\d)\s+[–-]\s+(\d\d:\d\d:\d\d)");
        UI<TextBlock>("SampleWindow").Text=!stats.Success?"":stats.Groups[1].Value+" samples"+
            (interval.Success?" from "+interval.Groups[1].Value+" to "+interval.Groups[2].Value:"")+".";
        if(stats.Success) {
            Metric("P95 frame time",stats.Groups[3].Value.Replace(',','.')+" ms");
            Metric("P99 frame time",stats.Groups[4].Value.Replace(',','.')+" ms");
        }
        var gen=Regex.Match(contents,@"(?i)\b(dlss|fsr|xess)\s+([2-9])x\b");
        if(gen.Success) Metric("Frame generation profile",gen.Groups[1].Value.ToUpperInvariant()+" "+gen.Groups[2].Value+"×");
        var resolution=Regex.Match(contents,@"\brender=(\d+)x(\d+)");
        if(resolution.Success) Metric("Render resolution",resolution.Groups[1].Value+" × "+resolution.Groups[2].Value);
    }
    private void Metric(string label,string value) {
        var grid=UI<Grid>("Metrics"); int row=grid.RowDefinitions.Count;
        grid.RowDefinitions.Add(new RowDefinition{Height=GridLength.Auto});
        var title=new TextBlock{Text=label,Margin=new Thickness(0,4,16,4),TextWrapping=TextWrapping.Wrap};
        var result=new TextBlock{Text=value,Margin=new Thickness(0,4,0,4),TextWrapping=TextWrapping.Wrap};
        Grid.SetRow(title,row); Grid.SetRow(result,row); Grid.SetColumn(result,1);
        grid.Children.Add(title); grid.Children.Add(result);
    }
    private void OpenFile(string path) {
        try {
            if(!File.Exists(path) && !Directory.Exists(path)) { Status("This file or folder is not available yet."); return; }
            Process.Start(new ProcessStartInfo(path){UseShellExecute=true});
        } catch(Win32Exception e) { Status(e.Message); }
    }
    private void RefreshMemory() {
        if(!prefs.ShowMemory || page!="Play") return;
        try {
            ulong physical,commit; Launcher.AvailableMemory(out physical,out commit);
            var ram=UI<TextBlock>("Ram");
            ram.Text=(physical/1073741824d).ToString("0.0",CultureInfo.InvariantCulture)+" GiB of RAM available.";
            ram.ToolTip="Launch requires 21 GiB of free RAM and commit headroom. Available commit: "+
                (commit/1073741824d).ToString("0.0",CultureInfo.InvariantCulture)+" GiB.";
        } catch(Win32Exception) { UI<TextBlock>("Ram").Text="Memory reading unavailable."; }
    }
    private void ArmAuto() {
        if(page=="Play" && prefs.Auto && !busy) { countdown.Restart(); displayedSecond=-1; ShowLaunch(); }
    }
    private void PauseAuto() { if(countdown.IsRunning) { countdown.Reset(); displayedSecond=-1; ShowLaunch(); } }
    private void ShowLaunch() {
        UI<TextBlock>("StartText").Text=countdown.IsRunning?"Start in "+Math.Max(1,prefs.Delay-(int)countdown.Elapsed.TotalSeconds)+"s":"Start game";
    }
    private void Update() {
        if(DateTime.UtcNow>=nextMemory) { nextMemory=DateTime.UtcNow.AddSeconds(1); RefreshMemory(); }
        if(!countdown.IsRunning || busy) return;
        if(!Window.IsActive) { PauseAuto(); return; }
        int elapsed=(int)countdown.Elapsed.TotalSeconds;
        if(elapsed>=prefs.Delay) { Begin(false,false); return; }
        if(elapsed!=displayedSecond) { displayedSecond=elapsed; ShowLaunch(); }
    }
    private void OnKey(object sender,KeyEventArgs e) {
        if(busy) return;
        PauseAuto();
        Key key=e.Key==Key.System?e.SystemKey:e.Key;
        if(Keyboard.FocusedElement is ComboBoxItem || UI<ComboBox>("PlayLocation").IsDropDownOpen ||
           UI<ComboBox>("SettingsLocation").IsDropDownOpen || UI<ComboBox>("Delay").IsDropDownOpen ||
           UI<ComboBox>("Defaults").IsDropDownOpen) return;
        if(key==Key.Left && Keyboard.Modifiers==ModifierKeys.Alt) { Back(); e.Handled=true; return; }
        if(Keyboard.Modifiers!=ModifierKeys.None || Keyboard.FocusedElement is TextBox || Keyboard.FocusedElement is ComboBox) return;
        if(key==Key.Escape) { if(history.Count>0) Back(); else Window.Close(); e.Handled=true; return; }
        if(key==Key.B) { SwitchPage("Route",true); e.Handled=true; return; }
        if(key==Key.N && page=="Route" && series!=null) { Begin(true,true); e.Handled=true; return; }
        if(key==Key.Enter && !(Keyboard.FocusedElement is Button)) {
            if(page=="Profiles") UseProfile(); else if(page=="Play"||page=="Route") Begin(page=="Route",false); else return;
            e.Handled=true; return;
        }
        if(page!="Profiles" && page!="Play") return;
        char shortcut=(char)KeyInterop.VirtualKeyFromKey(key);
        if(key>=Key.NumPad0 && key<=Key.NumPad9) shortcut=(char)('0'+key-Key.NumPad0);
        if(items.ContainsKey(shortcut) && (!editingRoute || baseline || shortcut=='D')) {
            if(page=="Profiles") { UI<ListBox>("Profiles").SelectedItem=items[shortcut]; UseProfile(); }
            else { selected=shortcut; PlayLabels(); }
            e.Handled=true;
        }
    }
    private void Begin(bool route,bool end) {
        if(busy) return;
        if(checkingHeap) { Status("Wait for the NVIDIA profile check to finish."); return; }
        PauseAuto();
        try {
            string shown=series;
            LoadSeries();
            if(shown!=series || (!route && series!=null) || (route && !baseline && routeChoice!='D')) {
                routeChoice=next;
                SwitchPage(series==null?"Play":"Route",true); RouteLabels();
                Status(series==null?"The route series ended. Review the current profile.":"An active route series is using the route save. Review it before starting."); return;
            }
            if(end && series==null) return;
            TrialMenu.Action=end?"end "+series:route?(series??"new"):null;
            busy=true; UI<TabControl>("Pages").IsEnabled=false; UI<Button>("Back").IsEnabled=false;
            Status(end?"Ending series…":"Preparing launch…");
            Action<string> status=s=>Window.Dispatcher.BeginInvoke(new Action(delegate { Status(s); }));
            char choice=end?'\0':route?routeChoice:selected;
            var worker=new Thread(delegate() {
                try { run(choice,status); Window.Dispatcher.BeginInvoke(new Action(delegate { busy=false; ExitCode=0; Window.Close(); })); }
                catch(Exception e) { Window.Dispatcher.BeginInvoke(new Action(delegate { Recover(e.Message); })); }
            });
            worker.SetApartmentState(ApartmentState.STA); worker.Start();
        } catch(Exception e) { Recover(e.Message); }
    }
    private void Recover(string message) {
        busy=false; ExitCode=1; UI<TabControl>("Pages").IsEnabled=true;
        UI<Button>("Back").IsEnabled=history.Count!=0; Status(message);
    }
}
