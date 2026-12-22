using System;
using System.IO;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using Microsoft.Win32;

internal sealed class InstallationPicker
{
    private sealed class Candidate {
        internal readonly string Path;
        internal readonly bool? Compatible;
        private readonly bool runner;
        internal Candidate(string path,bool isRunner) {
            Path=path; runner=isRunner;
            if(!runner) return;
            try { Compatible=RuntimeLocation.IsSupportedRunner(path); }
            catch(IOException) { }
            catch(UnauthorizedAccessException) { }
        }
        public override string ToString() {
            return (runner ? (Compatible==true ? "0.7.5" : Compatible==false ? "Other build" : "Unverified")+"   ·   " : "")+Path;
        }
    }

    private readonly Window window = new Window {
        Title="Fun " + FunBuild.Version + " setup", Width=820, SizeToContent=SizeToContent.Height,
        MinWidth=560, WindowStartupLocation=WindowStartupLocation.CenterScreen
    };
    private readonly ComboBox games = new ComboBox(), runners = new ComboBox();
    private readonly CheckBox separate = new CheckBox { Content="Install a separate VODKA 0.7.5 runtime", Margin=new Thickness(0,8,0,8) };
    private readonly TextBlock status = new TextBlock { Text="Looking for installed files…", TextTrimming=TextTrimming.CharacterEllipsis };
    private readonly Button confirm = new Button { Content="Use these paths", IsDefault=true, MinWidth=120, Padding=new Thickness(8,4,8,4) };
    private readonly CancellationTokenSource cancellation = new CancellationTokenSource();
    private bool updating, gameChosen, runnerChosen, started, useSeparateExplicit;
    private static string Selected(ComboBox box) {
        var item=box.SelectedItem as Candidate;
        return item==null ? null : item.Path;
    }
    internal string GamePath { get { return Selected(games); } }
    internal string RunnerPath { get { return separate.IsChecked==true ? null : Selected(runners); } }

    internal InstallationPicker(string configuredRoot)
    {
        var panel=new StackPanel { Margin=new Thickness(22) };
        panel.Children.Add(new TextBlock { Text="Find your installation",FontSize=23,Margin=new Thickness(0,0,0,8) });
        panel.Children.Add(status);
        AddPicker(panel,"Game executable",games,InstallationSearch.Game);
        AddPicker(panel,"VODKA executable",runners,InstallationSearch.Runner);
        panel.Children.Add(separate);
        var actions=new StackPanel { Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,Margin=new Thickness(0,12,0,0) };
        var cancel=new Button { Content="Cancel", IsCancel=true, MinWidth=80, Padding=new Thickness(8,4,8,4), Margin=new Thickness(0,0,8,0) };
        actions.Children.Add(cancel); actions.Children.Add(confirm); panel.Children.Add(actions);
        window.Content=panel;
        games.SelectionChanged+=delegate { if (!updating) gameChosen=games.SelectedIndex>=0; State(); };
        runners.SelectionChanged+=delegate { if (!updating) runnerChosen=runners.SelectedIndex>=0; State(); };
        separate.Click+=delegate { useSeparateExplicit=true; State(); };
        confirm.Click+=delegate {
            if (!InstallationSearch.Matches(GamePath,InstallationSearch.Game)) {
                Forget(games); status.Text="The selected game file is unavailable. Choose another copy."; return;
            }
            if (separate.IsChecked!=true && !InstallationSearch.Matches(RunnerPath,InstallationSearch.Runner)) {
                Forget(runners); status.Text="The selected VODKA file is unavailable. Choose another copy."; return;
            }
            window.DialogResult=true;
        };
        window.Closed+=delegate { cancellation.Cancel(); };
        window.ContentRendered+=delegate {
            if (started) return;
            started=true;
            var worker=new Thread(() => Search(configuredRoot)) {IsBackground=true,Name="Fun installation search",Priority=ThreadPriority.BelowNormal};
            worker.SetApartmentState(ApartmentState.STA);
            worker.Start();
        };
        State();
    }

    internal bool Show() { return window.ShowDialog()==true; }

    private void AddPicker(Panel panel,string title,ComboBox choices,string filename)
    {
        panel.Children.Add(new TextBlock {Text=title, Margin=new Thickness(0,17,0,4)});
        var row=new DockPanel();
        var browse=new Button {Content="Browse…", Padding=new Thickness(9,3,9,3), Margin=new Thickness(8,0,0,0)};
        DockPanel.SetDock(browse,Dock.Right); row.Children.Add(browse); row.Children.Add(choices); panel.Children.Add(row);
        browse.Click+=delegate {
            var picker=new OpenFileDialog { Title="Select " + filename, Filter=filename + "|" + filename };
            if (picker.ShowDialog(window)==true && InstallationSearch.Matches(picker.FileName,filename))
                Add(choices,new Candidate(picker.FileName,choices==runners),true);
        };
    }

    private void Add(ComboBox box,Candidate item,bool manual)
    {
        int index=-1;
        for(int i=0;i<box.Items.Count;i++)
            if(InstallationSearch.Names.Equals(((Candidate)box.Items[i]).Path,item.Path)){index=i;break;}
        if(index>=0 && !manual) return;
        updating=true;
        try {
            if(index<0) index=box.Items.Add(item);
            if(manual || box.Items.Count==1) box.SelectedIndex=index;
            else if(!(box==games ? gameChosen : runnerChosen)) {
                int recommended=-1;
                if(box==runners) {
                    for(int i=0;i<box.Items.Count;i++) if(((Candidate)box.Items[i]).Compatible==true) {
                        if(recommended>=0){recommended=-1;break;}
                        recommended=i;
                    }
                }
                box.SelectedIndex=recommended;
            }
            if(manual) {
                if(box==games) gameChosen=true;
                else { runnerChosen=true; separate.IsChecked=false; useSeparateExplicit=true; }
            }
        } finally { updating=false; }
        State();
    }

    private void Forget(ComboBox box)
    {
        var missing=box.SelectedItem;
        if(missing!=null) box.Items.Remove(missing);
        if(box.Items.Count==1) box.SelectedIndex=0;
        State();
    }

    private void State()
    {
        runners.IsEnabled=separate.IsChecked!=true;
        runners.ToolTip=runners.SelectedItem; games.ToolTip=games.SelectedItem;
        confirm.IsEnabled=games.SelectedItem!=null && (separate.IsChecked==true || runners.SelectedItem!=null);
    }

    private void Post(Action change)
    {
        if(!cancellation.IsCancellationRequested)
            window.Dispatcher.BeginInvoke(DispatcherPriority.Background,new Action(delegate { if(!cancellation.IsCancellationRequested) change(); }));
    }

    private void Search(string root)
    {
        try {
            var drives=InstallationSearch.LocalDrives();
            InstallationSearch.Find(InstallationSearch.PriorityFolders(drives,root),drives,cancellation.Token,
                file=>{
                    bool isRunner=InstallationSearch.Names.Equals(Path.GetFileName(file),InstallationSearch.Runner);
                    var item=new Candidate(file,isRunner);
                    Post(delegate { Add(isRunner?runners:games,item,false); });
                },
                folder=>Post(delegate { status.Text="Searching  ·  "+folder; }));
            Post(delegate {
                if(runners.Items.Count==0 && !useSeparateExplicit) separate.IsChecked=true;
                status.Text=games.Items.Count==0 ? "Game not found. Use Browse to choose its executable." :
                    runners.Items.Count==0 ? "Game found. Choose an existing VODKA or install 0.7.5." :
                    games.Items.Count>1 || runners.Items.Count>1 ? "Multiple copies found. Select the paths you use." : "Installation found.";
                State();
            });
        } catch(Exception error) {
            Post(delegate { status.Text="Search stopped. Browse to choose your files."; status.ToolTip=error.Message; });
        }
    }
}
