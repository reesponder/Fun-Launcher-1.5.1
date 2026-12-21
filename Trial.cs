using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Diagnostics;
using System.Text;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
using System.Windows.Forms;
using System.Threading;
using System.Globalization;

internal sealed partial class DriveReport {
    static readonly string App=Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,@"..\vodka-v0.7.5\app"));
    static readonly string Original=Path.Combine(App,"data");
    static readonly string Scratch=Path.Combine(App,"trial-tmp");
    const string Title="7952987A";
    static string ReadEnv(string name){return Environment.GetEnvironmentVariable(name)??"";}
    static void CheckPath(string p) {
        if((File.GetAttributes(p)&FileAttributes.ReparsePoint)!=0) throw new IOException("Nieobsługiwane dowiązanie: "+p);
    }
    static void ListFiles(string path,List<string> files) {
        CheckPath(path);
        foreach(string item in Directory.EnumerateFileSystemEntries(path)){
            CheckPath(item);
            if(Directory.Exists(item))ListFiles(item,files);
            else files.Add(item);
        }
    }
    static string Hash(Stream stream) {
        using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");
    }
    // Only the working data required to replay the current profile. No cache, dump,
    // old logs, game installation, hardlinks or permanently stored save snapshot.
    internal static string Input(string root,string target) {
        CheckPath(root);string title=Path.Combine(root,Title);CheckPath(title);
        var files=new List<string>();
        ListFiles(Path.Combine(title,"saves"),files);
        if(!files.Any(f=>Path.GetFileName(f)=="0" && new FileInfo(f).Length>65536 && f.Contains(@"\SARC")))
            throw new InvalidDataException("Brak użytkowego zapisu gry. Test nie utworzy nowej gry.");
        ListFiles(Path.Combine(title,"storage"),files);
        string ini=Path.Combine(title,"settings.ini");CheckPath(ini);files.Add(ini);
        var manifest=new StringBuilder();long bytes=0;
        foreach(string area in new[]{"saves","storage"}){
            string top=Path.Combine(title,area);
            foreach(string d in new[]{top}.Concat(Directory.EnumerateDirectories(top,"*",SearchOption.AllDirectories)).OrderBy(v=>v,StringComparer.Ordinal)){
                string rel=d.Substring(root.Length+1);
                manifest.Append(rel).Append('|').AppendLine(Directory.GetLastWriteTimeUtc(d).Ticks.ToString(Inv));
                if(target!=null)Directory.CreateDirectory(Path.Combine(target,rel));
            }
        }
        foreach(string path in files.OrderBy(f=>f,StringComparer.Ordinal)){
            string rel=path.Substring(root.Length+1);var meta=new FileInfo(path);
            bytes+=meta.Length;
            if(bytes>32L*1024*1024)throw new IOException("Nietypowy rozmiar danych profilu. Przerwano.");
            using(var src=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
                manifest.Append(rel).Append('|').Append(meta.LastWriteTimeUtc.Ticks).Append('|').AppendLine(Hash(src));
                if(target!=null){
                    string output=Path.Combine(target,rel);
                    Directory.CreateDirectory(Path.GetDirectoryName(output));
                    src.Position=0;using(var dest=new FileStream(output,FileMode.CreateNew,FileAccess.Write,FileShare.None))src.CopyTo(dest);
                    File.SetLastWriteTimeUtc(output,meta.LastWriteTimeUtc);
                }
            }
        }
        if(target!=null){
            foreach(string d in Directory.EnumerateDirectories(target,"*",SearchOption.AllDirectories).OrderByDescending(d=>d.Length))
                Directory.SetLastWriteTimeUtc(d,Directory.GetLastWriteTimeUtc(Path.Combine(root,d.Substring(target.Length+1))));
        }
        using(var stream=new MemoryStream(Encoding.UTF8.GetBytes(manifest.ToString())))return Hash(stream);
    }
    static bool Busy() {return Process.GetProcessesByName("vodka").Length!=0 || Process.GetProcessesByName("larp").Length!=0;}
    internal static string ScratchPath(string token){
        if(!Regex.IsMatch(token,@"\A[0-9a-f]{16}\z"))throw new InvalidDataException("Nieprawidłowy katalog próby.");
        return Path.Combine(Scratch,token);
    }
    internal static string Prepare(string token,string digest) {
        string p=ScratchPath(token);
        Directory.CreateDirectory(Scratch); CheckPath(Scratch);
        if(Directory.Exists(p))throw new IOException("Próba już istnieje.");
        Directory.CreateDirectory(p);CheckPath(p);
        File.WriteAllText(Path.Combine(p,".route-owner"),token);
        if(Input(Original,p)!=digest || Input(p,null)!=digest || Input(Original,null)!=digest)
            throw new InvalidDataException("Zmieniono stan gry lub ustawienia. Zakończ serię N i zacznij nową.");
        return p;
    }
    internal static void Discard(string token){
        string p=ScratchPath(token);
        if(!Directory.Exists(p)||Busy())return;
        CheckPath(Scratch);CheckPath(p);
        string owner=Path.Combine(p,".route-owner");
        if(!File.Exists(owner)||File.ReadAllText(owner)!=token)return;
        var files=new List<string>();ListFiles(p,files);
        foreach(var f in files)if(f!=owner)File.Delete(f);
        foreach(var d in Directory.EnumerateDirectories(p,"*",SearchOption.AllDirectories).OrderByDescending(d=>d.Length))
            Directory.Delete(d,false);
        File.Delete(owner);Directory.Delete(p,false);
    }
    static string GetRun(string folder,string name) {
        if(!Regex.IsMatch(name,@"\A\d{3}-[DRAWSXM34]\z"))throw new InvalidDataException("Błędna nazwa przebiegu.");
        return Path.Combine(folder,name);
    }
    internal static Route Reference(string folder){
        string file=Path.Combine(folder,"wzorzec.txt");
        if(!File.Exists(file))return null;
        var route=Route.Load(GetRun(folder,File.ReadAllText(file).Trim()),null);
        if(!route.Done || route.Issues.Count>0)throw new InvalidDataException("Niepełny wzorzec. Zacznij nową serię.");
        return route;
    }
    static IEnumerable<string> Runs(string folder) {
        return Directory.GetDirectories(folder).Where(p=>Regex.IsMatch(Path.GetFileName(p),@"\A\d{3}-[DRAWSXM34]\z")).OrderBy(p=>p);
    }
    static void Recover(string folder){
        if(!Directory.Exists(folder))return;
        foreach(var dir in Runs(folder).ToList()){
            if(!File.Exists(Path.Combine(dir,"token.txt")))continue;
            string token=File.ReadAllText(Path.Combine(dir,"token.txt")).Trim();
            if(!File.Exists(Path.Combine(dir,"wynik.csv")))Finish(folder,dir,token);
            Discard(token);
        }
        Index(folder);
    }
    static int Session(string action,string request){
        using(var guard=new Mutex(false,@"Local\GTA Route Trial")){
            try{if(!guard.WaitOne(0))throw new IOException("Test jest już uruchomiony.");}catch(AbandonedMutexException){}
            try{
                if(Busy())throw new IOException("Najpierw zamknij grę.");
                Directory.CreateDirectory(TrialMenu.Root);
                bool active=TrialMenu.Load(DateTime.UtcNow);
                if(File.Exists(TrialMenu.Current))Recover(TrialMenu.Folder(File.ReadAllLines(TrialMenu.Current)[0]));
                if(action=="--end"){
                    if(active && request==TrialMenu.Id)File.Delete(TrialMenu.Current);
                    Console.WriteLine("Seria zamknięta. Kolejny start będzie zwykły.");
                    Thread.Sleep(1250);return 0;
                }
                string profile=ReadEnv("GTAVIPROFILE");
                if(profile.Length!=1 || TrialMenu.Order.IndexOf(profile[0])<0)throw new InvalidDataException("Błędny profil.");
                if(Busy())throw new IOException("Gra już działa.");
                string digest=Input(Original,null);
                string folder;
                if(request=="new"){
                    if(active || profile!="D")throw new InvalidDataException("Nowa seria zaczyna się od D.");
                    var now=DateTime.UtcNow;
                    string id=now.ToLocalTime().ToString("yyyyMMdd-HHmmss",Inv)+"-"+Guid.NewGuid().ToString("N").Substring(0,6);
                    folder=TrialMenu.Folder(id);Directory.CreateDirectory(folder);
                    WriteAtomic(Path.Combine(folder,"stan.txt"),digest);
                    WriteAtomic(TrialMenu.Current,id+"\r\n"+now.Ticks.ToString(Inv));
                }else{
                    if(!active || request!=TrialMenu.Id || !TrialMenu.Load(DateTime.UtcNow))
                        throw new IOException("Seria wygasła. Wybierz B, aby rozpocząć nową.");
                    folder=TrialMenu.Folder(request);
                    if(File.ReadAllText(Path.Combine(folder,"stan.txt")).Trim()!=digest)
                        throw new IOException("Wyjściowy stan gry zmienił się. N kończy serię, B zaczyna nową.");
                }
                Route reference=Reference(folder);
                if(reference==null && profile!="D")throw new IOException("Brak wzorca D.");
                string dir=GetRun(folder,(Runs(folder).Count()+1).ToString("000",Inv)+"-"+profile);
                if(Directory.Exists(dir))throw new IOException("Katalog zajęty.");
                Directory.CreateDirectory(dir);
                string token=Guid.NewGuid().ToString("N").Substring(0,16);
                WriteAtomic(Path.Combine(dir,"token.txt"),token);
                try {
                    string data=Prepare(token,digest);
                    WriteAtomic(Path.Combine(dir,"wejscie.txt"),digest+"\r\n"+profile);
                    string cmd=Path.GetFullPath(Path.Combine(App,@"..\Start VODKA.cmd"));
                    var psi=new ProcessStartInfo(Path.Combine(Environment.SystemDirectory,"cmd.exe"),"/d /s /c \"\""+cmd+"\" bench\""){
                        UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(cmd)};
                    psi.EnvironmentVariables["GTAVI_TRIAL_DIR"]=dir;
                    psi.EnvironmentVariables["GTAVI_TRIAL_DATA"]=data;
                    Console.WriteLine("TEST   "+dir+"\nStan zweryfikowany   "+digest.Substring(0,16));
                    if(Busy())throw new IOException("Inna gra uruchomiona w trakcie przygotowania.");
                    using(var child=Process.Start(psi)){
                        try{
#if !TRIAL_TEST
                            using(var panel=new TrialPanel(child,dir,profile,reference))Application.Run(panel);
#endif
                        }finally{child.WaitForExit();}
                    }
                    Finish(folder,dir,token);Index(folder);
                    Console.WriteLine(File.ReadAllText(Path.Combine(dir,"wynik.txt")));
                }finally{Discard(token);}
                return 0;
            }finally{guard.ReleaseMutex();}
        }
    }

    internal static void Finish(string folder,string dir,string token) {
        try{
            var analysis=new DriveReport();
            analysis.Read(Path.Combine(dir,"play.err.log"));
            string profile=Path.GetFileName(dir).Substring(4);
            var route=Route.Load(dir,Reference(folder));
            string envPath=Path.Combine(dir,"wejscie.txt");
            if(File.ReadAllLines(envPath)[0]!=File.ReadAllText(Path.Combine(folder,"stan.txt")).Trim())
                route.Flag("inny stan początkowy");
            string output=File.ReadAllText(Path.Combine(dir,"play.log")).Replace('/','\\');
            if(output.IndexOf(ScratchPath(token)+@"\7952987A\storage",StringComparison.OrdinalIgnoreCase)<0)route.Flag("brak potwierdzenia katalogu roboczego");
            analysis.Save(dir,dir,"Test "+profile,"trial");
            analysis.Score(folder,dir,profile,route,output);
        } catch(Exception e) {
            WriteAtomic(Path.Combine(dir,"wynik.txt"),"Pominięto próbę. "+e.Message);
            WriteAtomic(Path.Combine(dir,"wynik.csv"),Path.GetFileName(dir)+";BRAK DANYCH;;;;;;;;;;");
        }
    }
    static string Gen(string profile){return "M34".Contains(profile)?"dlss":profile=="X"?"xess":"fsr";}
    static string Mult(string profile){return "34".Contains(profile)?profile:"2";}
    string Segment(StringBuilder s,string label,DateTime begin,DateTime end,Route route) {
        double seconds=(end-begin).TotalSeconds;
        var a=samples.Where(w=>w.Time>=begin.AddSeconds(5.3) && w.Time<end && w.N>0 && w.Draws>0).ToList();
        if(seconds<=0 || a.Count<10 || a.Count*5<0.82*seconds)route.Flag("mało próbek "+label);
        if(a.Any(w=>w.Draws<500))route.Flag("menu lub ładowanie w pomiarze");
        double fps=Median(a.Select(w=>w.Fps)),delta=Median(a.Select(w=>w.Jitter)),p95=Median(a.Select(w=>w.P95));
        int count=stalls.Count(h=>h.Time>=begin && h.Time<end && h["dt_ms"]>=100);
        double rate=count*60/Math.Max(seconds,1);
        s.AppendLine(Describe(label,a));
        s.AppendLine("   "+Clock(begin)+" – "+Clock(end)+"   odstępy ≥100 ms    "+count+"   na minutę "+F(rate));
        return String.Join(";",new[]{fps,delta,p95,rate,seconds}.Select(CsvNum));
    }
    internal void Score(string folder,string dir,string profile,Route route,string output) {
        var s=new StringBuilder("TEST TRASY    "+Path.GetFileName(dir)+"\r\n");
        s.AppendLine(route.Summary());
        string gen=Gen(profile), mult=Mult(profile);
        string wanted=profile=="R"?"normal-unthrottled":profile=="A"?"above":"demand_above_normal";
        s.AppendLine("Oczekiwany FG   "+gen+" "+mult+"×      Log   "+generator);
        if(changed)route.Flag("zmiana FG lub NR w menu");
        if(priority!=wanted && !(profile=="A" && priority=="above_normal") &&
            !(profile=="R" && priority=="normal_unthrottled"))route.Flag("niepotwierdzony priorytet "+wanted);
        if(!heap.Contains("1024 MiB"))route.Flag("niepotwierdzone 1024 MiB");
        if(renderer!="render=1920x1080 output=1920x1080")route.Flag("niepotwierdzone 1080p");
        foreach(string value in new[]{"texture_detail=full","traffic_density=0.65","crowd_density=1.0","frame_generator="+gen,"frame_generation="+mult+"x"})
            if(!output.Contains(value+" (LARP_"))route.Flag("brak "+value);
        if(!generator.StartsWith(gen,StringComparison.OrdinalIgnoreCase))route.Flag("inny lub nieaktywny generator");
        if(gen!="fsr" && (shown.Count==0 || Median(shown.Select(n=>(double)n))<int.Parse(mult)))route.Flag("niepotwierdzony mnożnik "+mult+"x");
        if(gen=="fsr" && !generator.Contains("(2x)"))route.Flag("brak wpisu FSR 2x");
        if(!route.Done)route.Flag("niepełna trasa");
        string numbers=";;;;;;;;;";
        if(route.Done){
            WriteAtomic(Path.Combine(dir,"trasa.svg"),route.Map());
            s.AppendLine(Header);
            numbers=Segment(s,"Jazda",route.Start.At,route.Exit.At,route)+";"+Segment(s,"Spacer",route.Exit.At,route.Exit.At.AddSeconds(Route.WalkSeconds),route);
        }
        bool reference=route.Ref==null && profile=="D" && route.Issues.Count==0;
        if(route.Ref==null && profile!="D")route.Flag("brak wzorca");
        string verdict=route.Issues.Count>0?"POMIŃ":reference?"WZORZEC":"OK";
        s.AppendLine("Ocena    "+verdict+"    "+String.Join("  /  ",route.Issues));
        s.AppendLine("Porównujemy bazowy FPS, Δ, P95 i odstępy ≥100 ms na minutę. FSR zgłasza tryb, liczba wyświetlonych klatek nie jest mierzona.");
        WriteAtomic(Path.Combine(dir,"wynik.txt"),s.ToString());
        if(reference)WriteAtomic(Path.Combine(folder,"wzorzec.txt"),Path.GetFileName(dir));
        WriteAtomic(Path.Combine(dir,"wynik.csv"),Path.GetFileName(dir)+";"+verdict+";"+numbers);
    }
    internal static void Index(string folder) {
        var lines=Runs(folder).Select(p=>Path.Combine(p,"wynik.csv")).Where(File.Exists).Select(p=>File.ReadAllText(p).Trim()).ToArray();
        string header="proba;ocena;jazda_fps;jazda_delta_ms;jazda_p95_ms;jazda_100_min;jazda_s;spacer_fps;spacer_delta_ms;spacer_p95_ms;spacer_100_min;spacer_s";
        WriteAtomic(Path.Combine(folder,"porownanie.csv"),header+"\r\n"+String.Join("\r\n",lines)+"\r\n");
        var good=lines.Select(x=>x.Split(';')).Where(a=>a.Length==12 && (a[1]=="OK"||a[1]=="WZORZEC")).ToList();
        var plan=new StringBuilder();
        bool hasRef=File.Exists(Path.Combine(folder,"wzorzec.txt"));
        var tried=lines.Select(x=>x[4]).ToList();
        string left=hasRef?new String(TrialMenu.Order.Substring(1,8).Where(c=>!tried.Contains(c)).ToArray()):"D";
        plan.AppendLine(left.Length>0?left.Substring(0,1):"D");
        plan.AppendLine("Próby: "+(lines.Length==0?"brak":String.Join("   ",lines.Select(x=>x.Split(';')[0]+(x.Contains(";OK;")||x.Contains(";WZORZEC;")?"":"!")))));
        if(left.Length==0)plan.AppendLine("Powtórz D dla kontroli, potem dwa najlepsze profile w odwrotnej kolejności.");
        if(lines.Length>0 && !lines.Last().Contains(";OK;") && !lines.Last().Contains(";WZORZEC;")){
            string result=File.ReadAllText(Path.Combine(GetRun(folder,lines.Last().Split(';')[0]),"wynik.txt"));
            plan.AppendLine("Ostatnia próba pominięta. "+(result.Split('\n').FirstOrDefault(l=>l.StartsWith("Ocena"))??result.Split('\n')[0]).Trim());
        }
        if(hasRef) {
            Route r=Reference(folder);
            plan.AppendLine("Wzorzec D    jazda "+TimeSpan.FromSeconds(r.DriveTime).ToString(@"mm\:ss")+"   spacer 03:30");
        }
        WriteAtomic(Path.Combine(folder,"plan.txt"),plan.ToString());
        var table=new StringBuilder();
        table.AppendLine("TEST TRASY     "+Path.GetFileName(folder)+"     Wyniki pogrupowane według profilu");
        table.AppendLine("Mediany z ważnych prób. Porównuj D/R/A/W/S z FSR 2×. Pozostałe FG oceniaj osobno.");
        table.AppendLine("Δ, P95 i liczba odstępów ≥100 ms/min   mniej = lepiej. FPS jest bazowy.");
        table.AppendLine("\r\nProfil  n        Jazda                               Spacer");
        table.AppendLine("            FPS     Δ ms    P95 ms   ≥100/min     FPS     Δ ms    P95 ms  ≥100/min");
        foreach(var g in good.GroupBy(a=>a[0][4])){
            table.AppendFormat("{0}      {1,2}",g.Key,g.Count());
            foreach(int i in new[]{2,3,4,5,7,8,9,10})table.AppendFormat("{0,9}",F(Median(g.Select(a=>double.Parse(a[i],Inv)))));
            table.AppendLine();
        }
        table.AppendLine("\r\n"+plan.ToString().Substring(1).Trim());
        table.AppendLine("Wykrzyknik oznacza próbę pominiętą. Szczegóły są w pliku wynik.txt w jej folderze.");
        WriteAtomic(Path.Combine(folder,"wyniki.txt"),table.ToString());
        WriteAtomic(Path.Combine(TrialMenu.Root,"Ostatnia seria.txt"),table.ToString());
    }
}
