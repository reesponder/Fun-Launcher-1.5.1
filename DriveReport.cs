using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

// Runs as the desktop user, once the game has released its logs.
internal sealed partial class DriveReport
{
    static readonly CultureInfo Inv = CultureInfo.InvariantCulture;
    static readonly CultureInfo Pl = CultureInfo.GetCultureInfo("pl-PL");
    static readonly Regex Escape = new Regex(@"\x1B\[[0-9;]*m",RegexOptions.Compiled);
    static readonly Regex Field = new Regex(@"\b(\w+)=(-?\d+(?:\.\d+)?)",RegexOptions.Compiled);
    static readonly Regex Frames = new Regex(@"host: ([\d.]+) fps, ([\d.]+) ms/frame \(([\d.]+) ms preparing:.*?\), (\d+) draws/frame",RegexOptions.Compiled);
    static readonly Regex Timing = new Regex(@"times between presents over (\d+) frames:.*?median ([\d.]+), 95th percentile ([\d.]+), 99th ([\d.]+), longest ([\d.]+);.*?median ([\d.]+) ms, 95th percentile ([\d.]+)",RegexOptions.Compiled);
    static readonly int[] Limits = { 4500, 6500, 9000, Int32.MaxValue };
    static readonly string[] Buckets = { "4500–6499", "6500–8999", "9000+" };
    static readonly string[] Phase = { "brak danych", "kierowca", "poza fotelem kierowcy", "zmiana" };
    static readonly UTF8Encoding Utf8 = new UTF8Encoding(true);

    class Window
    {
        public DateTime Time;
        public double Fps, Ms, Prep, Draws;
        public double N, Median, P95, P99, Worst, Jitter, Jitter95;
        public int Seat;
    }
    class Event
    {
        public DateTime Time;
        public Dictionary<string,double> Values = new Dictionary<string,double>();
        public double this[string key] { get { double n; return Values.TryGetValue(key,out n) ? n : Double.NaN; } }
        public Event(DateTime t,string line) {
            Time=t;
            foreach(Match m in Field.Matches(line)) Values[m.Groups[1].Value]=Num(m,2);
        }
    }
    readonly List<Window> samples=new List<Window>();
    readonly List<Event> stalls=new List<Event>(), memory=new List<Event>(), traces=new List<Event>();
    readonly List<int> shown = new List<int>();
    readonly List<string> evidence = new List<string>();
    DateTime first, last;
    string generator = "", priority = "", renderer = "", heap = "", neural = "", mfg = "";
    int pauses, errors;
    bool sawDriver, changed;

    static double Num(Match m,int i) { return double.Parse(m.Groups[i].Value,Inv); }
    static string Value(string s,string pattern) { return Regex.Match(s,pattern).Groups[1].Value; }
    static double Median(IEnumerable<double> values) {
        double[] a=values.Where(x=>!Double.IsNaN(x)).OrderBy(x=>x).ToArray();
        return a.Length==0 ? double.NaN : (a[(a.Length-1)/2]+a[a.Length/2])/2;
    }
    static string F(double x) { return double.IsNaN(x) ? "—" : x.ToString("0.0",Pl); }
    static string Ratio(double x,double y) { return x>0 && y>0 ? (100*(x/y-1)).ToString("+0.0;-0.0;0.0",Pl)+"%" : "—"; }
    static string Clock(DateTime t) { return t.ToLocalTime().ToString("HH:mm:ss",Inv); }
    static string CsvNum(double n) { return Double.IsNaN(n) ? "" : n.ToString("0.###", Inv); }
    void Read(string path) {
        Window pending=null;
        int seat=0;
        DateTime switchAt=DateTime.MinValue;
        foreach(string raw in File.ReadLines(path)) {
            string s=Escape.Replace(raw,"");
            DateTime t;
            if (s.Length<28 || !DateTime.TryParseExact(s.Substring(0,27),"yyyy-MM-dd'T'HH:mm:ss.ffffff'Z'",Inv,
                DateTimeStyles.AssumeUniversal|DateTimeStyles.AdjustToUniversal,out t)) continue;
            if(first==DateTime.MinValue) first=t;
            last=t;
            if(s.Contains("hitch: frame interval")) {
                var h=new Event(t,s); if(h["dt_ms"]>=65) stalls.Add(h);
            } else if(s.Contains("times between presents over ")) {
                var m=Timing.Match(s);
                pending=!m.Success ? null : new Window { Time=t, N=Num(m,1), Median=Num(m,2), P95=Num(m,3),
                    P99=Num(m,4), Worst=Num(m,5), Jitter=Num(m,6), Jitter95=Num(m,7) };
            } else if(s.Contains(" fps, ")) {
                var m=Frames.Match(s);
                if (!m.Success) continue;
                Window w=pending!=null && Math.Abs((t-pending.Time).TotalSeconds)<0.25 ? pending :
                    new Window { Median=Double.NaN,P95=Double.NaN,P99=Double.NaN,Worst=Double.NaN,Jitter=Double.NaN,Jitter95=Double.NaN };
                pending=null;
                w.Fps=Num(m,1);w.Ms=Num(m,2);w.Prep=Num(m,3);w.Draws=Num(m,4);
                w.Time=t; w.Seat=(t-switchAt).TotalSeconds<5.3 ? 3 : seat; samples.Add(w);
            } else if(s.Contains("card memory summary")) memory.Add(new Event(t,s));
            else if(s.Contains("deferred lists: submission time on the calling thread")) traces.Add(new Event(t,s));
            else if(s.Contains("seat=")) {
                string name=Value(s,@"\bseat=(\w+)");
                int next=name=="Driver" ? 1 : (name=="None" ? 2 : 0);
                if(next==1) sawDriver=true;
                if(seat!=next) { switchAt=t; seat=next; }
            } else if(s.Contains("lists: list calls are written")) priority=Value(s,"priority=\"([^\"]+)\"");
            else if(s.Contains("DLSS: feature made render=")) renderer=Value(s,@"(render=\d+x\d+ output=\d+x\d+)");
            else if(s.Contains("shader heap setting")) heap=s.Contains("is set") && s.Contains("0x40000000") ? "1024 MiB (flaga potwierdzona)" :
                s.Contains("is not set") ? "flaga nie była ustawiona w tej sesji" : "sprawdź wpis nvprofile";
            else if(s.Contains("MFG Unlocker:")) mfg=Value(s,@"MFG Unlocker: (.+)");
            else if(s.Contains("DLSS neural rendering:")) {
                if(s.Contains("off for the rest")) neural=Value(s,@"DLSS neural rendering: (.+)");
                if(s.Contains("first frame was evaluated")) neural="potwierdzono obliczenie klatki";
                if(s.Contains("NGX refused")) neural="NGX odrzucił obliczenie";
                if(s.Contains("selected runtime") || s.Contains("off for the rest") || s.Contains("first frame was evaluated"))
                    evidence.Add(Clock(t)+"  "+Value(s,@"(DLSS neural rendering:.+)"));
            } else if(s.Contains("frame generation: running") && s.Contains("presented_each=")) {
                double n=new Event(t,s)["presented_each"];
                if(n>=0 && n<=10) shown.Add((int)n);
            } else if(s.Contains("frame generation: on,")) {
                generator=Value(s,@"(\w+ frame generation: on, [^(]+\(\dx\))");
            } else if(s.Contains("XeSS frame generation: its swap chain presents")) generator="XeSS · aktywna prezentacja";
            else if(s.Contains("XeSS frame generation: generating shown=")) {
                generator="XeSS · generowanie potwierdzone";
                shown.Add((int)new Event(t,s)["shown"]);
            } else if(s.Contains("frame generation: paused")) pauses++;
            else if(s.Contains("frame generation: off;")) generator="wyłączone";
            else if ((s.Contains("frame generation") && (s.Contains(" WARN ") || s.Contains(" ERROR "))) ||
                s.Contains("Streamline: not set up") || s.Contains("Streamline: on;") ||
                s.Contains("settings: LARP_") || s.Contains("DLSS frame generation: showed one frame")) {
                if(s.Contains(" WARN ") || s.Contains(" ERROR ")) errors++;
                if(evidence.Count<14) evidence.Add(Clock(t)+"  "+s.Substring(33).Trim());
            }
        }
        if (first==DateTime.MinValue || samples.Count==0) throw new InvalidDataException("Brak pomiarów FPS w logu.");
        if(!sawDriver) foreach(Window w in samples) w.Seat=0;
    }

    static void WriteAtomic(string path,string content) {
        string part=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        try {
            File.WriteAllText(part,content,Utf8);
            if(File.Exists(path)) File.Replace(part,path,null);
            else File.Move(part,path);
        } finally { if(File.Exists(part)) File.Delete(part); }
    }
    string Describe(string title,List<Window> a) {
        if(a.Count==0) return title+"    brak próbek";
        return String.Format(Inv,"{0,-24} {1,4}   {2,6}     {3,6}      {4,6}    {5,6}",title,a.Count,
            F(Median(a.Select(w=>w.Fps))), F(Median(a.Select(w=>w.P95))),
            F(Median(a.Select(w=>w.P99))), F(Median(a.Select(w=>w.Jitter))));
    }
    const string Header="Scena                    Próbki   FPS     P95 ms      P99 ms   Δ ms";
    static List<Window> Bucket(IEnumerable<Window> data,int i) {
        return data.Where(w=>w.Draws>=Limits[i] && w.Draws<Limits[i+1]).ToList();
    }

    void Save(string logDir,string dir,string profile,string tag) {
        Directory.CreateDirectory(dir);
        string id=first.ToLocalTime().ToString("yyyy-MM-dd_HH-mm-ss",Inv);
        string prefix=Path.Combine(dir,id);
        // The reference was measured over the last 30 complete minutes.
        // New runs include the tail so a short walk right before exit is kept.
        DateTime end=tag=="baseline" ? last.AddTicks(-(last.Ticks % TimeSpan.TicksPerMinute)) : last.AddTicks(1);
        DateTime cutoff=end.AddMinutes(-30);
        // Keep the entire drive in CSV. The comparable window excludes the
        // startup menu and can be compared to the same bins in the old run.
        var scene=samples.Where(w=>w.Time>=cutoff && w.Time<end && w.Draws>=4500).ToList();
        var report=new StringBuilder();
        Action<string> line=s=>report.AppendLine(s);
        line("VODKA 0.7.5   /   "+id+" – "+Clock(last)+"   /   "+profile);
        line("Priorytet z logu   "+priority+"      Obraz   "+renderer);
        line("NVIDIA shader heap   "+(heap==""?"brak potwierdzenia":heap));
        line("Generator zgłoszony przez grę   "+(generator==""?"brak potwierdzenia":generator));
        if(mfg!="") line("MFG   "+mfg);
        if(shown.Count>0) {
            line("Odczyty klatek na prezentację   "+String.Join(", ",shown.GroupBy(n=>n).OrderBy(g=>g.Key).Select(g=>g.Key+"× w "+g.Count()+" odczytach")));
            string requested=tag=="baseline" || tag=="trial" ? "" : Environment.GetEnvironmentVariable("LARP_FRAME_GENERATION") ?? "";
            int goal;
            if(!int.TryParse(requested.TrimEnd('x','X'),out goal))
                int.TryParse(Value(generator,@"\((\d)x\)"),out goal);
            if(goal>=2 && shown.Max()<goal)
                line("UWAGA   cel "+goal+"×   /   maksimum w odczytach "+shown.Max()+"×. Brak potwierdzenia docelowego mnożnika.");
            else if(goal>=2)
                line("Potwierdzenie "+goal+"× lub więcej w "+shown.Count(n=>n>=goal)+" z "+shown.Count+" odczytów. Odczyty są okresowe.");
        }
        else line("Brak licznika skutecznego mnożnika. Sam wybór trybu nie potwierdza liczby dodatkowych klatek.");
        if(pauses>0 || errors>0) line("Wpisy o wstrzymaniu FG   "+pauses+"      Ostrzeżenia FG / ustawień   "+errors);
        line("Neural Rendering   "+(neural==""?"brak potwierdzonej aktywności":neural));
        string outLog=Path.Combine(logDir,"play.log");
        if(File.Exists(outLog)) foreach(string s in File.ReadLines(outLog)) {
            if (s.Contains("menu: ") && (s.Contains("neural_rendering") || s.Contains("frame_gen"))) changed=true;
            if(s.Contains("fixed by the environment:")) line("ENV z logu   "+Value(s,@"fixed by the environment: (.+)"));
        }
        if(changed) line("Uwaga   w czasie sesji zmieniano FG lub Neural Rendering. Wyniki mogą mieszać tryby.");
        if (renderer!="" && renderer!="render=1920x1080 output=1920x1080") line("UWAGA   wykryto rozdzielczość inną niż 1080p!");
        line("");line("OKNO   "+Clock(cutoff>first ? cutoff : first)+" – "+Clock(end)+"   /   od 4500 poleceń rysowania na klatkę");
        line(Header); line(Describe("Łącznie",scene));
        for(int i=0;i<3;i++) line(Describe(Buckets[i],Bucket(scene,i)));
        if (!scene.Any(w=>w.Seat==1)) line("Brak potwierdzonej jazdy w tych próbkach. Użyj godzin w CSV.");
        else foreach(int s in new[]{1,2}) line(Describe(Phase[s],scene.Where(w=>w.Seat==s).ToList()));
        line("");line("CAŁA SESJA   /   od 4500 poleceń, godziny lokalne");
        line(Header);
        foreach(var part in samples.Where(w=>w.Draws>=4500).GroupBy(w=>w.Time.ToLocalTime().ToString("HH:mm",Inv)))
            line(Describe(part.Key,part.ToList()));
        line("");line("FPS oznacza klatki bazowe. Tabela pokazuje mediany odczytów z okien ok. 5 s.");
        line("P95 i P99 to mediany percentyli z okien. Δ to typowa zmiana odstępu między klatkami.");
        line("Im mniej ms, tym lepiej. Liczba poleceń opisuje złożoność sceny, nie rozpoznaje lokacji.");
        var lag=stalls.Where(h=>h.Time>=cutoff && h.Time<end && h["draws"]>=4500).ToList();
        var mem=memory.Where(h=>h.Time>=cutoff && h.Time<end).ToList();
        var trace=traces.Where(h=>h.Time>=cutoff && h.Time<end).ToList();
        line("");line("DIAGNOSTYKA   /   to samo okno do 30 min");
        line("Odstępy ≥65 ms w złożonych scenach   "+lag.Count+"      w tym ≥100 ms   "+lag.Count(h=>h["dt_ms"]>=100));
        line("Mediany w tych zdarzeniach   obsługa list "+F(Median(lag.Select(e=>e["thin_wait_ms"])))+
            " ms   przygotowanie "+F(Median(lag.Select(e=>e["prep_ms"])))+" ms   oczekiwanie GPU "+
            F(Median(lag.Select(e=>e["gpu_wait_ms"])))+" ms   PSO "+F(Median(lag.Select(e=>e["pso_wait_ms"])))+" ms");
        if(trace.Count>0) line("Długie wysłania list   "+trace.Count+"      praca lokalna "+
            F(Median(trace.Select(e=>e["inline_us"]))/1000)+" ms      uśpienie "+
            F(Median(trace.Select(e=>e["sleep_us"]))/1000)+" ms");
        line("Czasy mogą się pokrywać. Nie sumuj ich. Oczekiwanie GPU nie mierzy zajętości GPU.");
        if(mem.Count>0) {
            line("Wolny RAM   min. "+F(mem.Min(e=>e["pc_ram_free_mb"])/1024)+" GiB      mediana "+F(Median(mem.Select(e=>e["pc_ram_free_mb"]))/1024)+" GiB");
            line("VRAM   mediana "+F(Median(mem.Select(e=>e["card_mb"])))+" / "+F(Median(mem.Select(e=>e["budget_mb"])))+
                " MiB      przy limicie "+F(100*mem.Sum(e=>e["at_budget_samples"])/mem.Sum(e=>e["budget_samples"]))+"% próbek");
        }
        var csv=new StringBuilder("time_local;fps;frame_ms;draws;prep_ms;median_ms;p95_ms;p99_ms;worst_ms;delta_ms;delta_p95_ms;frames;seat;last30\r\n");
        foreach(Window w in samples) {
            csv.Append(Clock(w.Time)).Append(';').Append(String.Join(";",new[]{w.Fps,w.Ms,w.Draws,w.Prep,w.Median,w.P95,w.P99,w.Worst,w.Jitter,w.Jitter95,w.N}.Select(CsvNum)));
            csv.Append(';').Append(Phase[w.Seat]).Append(';').AppendLine(w.Time>=cutoff && w.Time<end?"1":"0");
        }
        string reference=Path.Combine(dir,"baseline.csv");
        if (tag=="baseline") {
            if(!File.Exists(reference)) WriteAtomic(reference,csv.ToString());
        } else if(File.Exists(reference)) {
            var old=new List<Window>();
            foreach(string row in File.ReadLines(reference).Skip(1)) {
                string[] x=row.Split(';');
                double fps,draw,p95,jitter;
                if(x.Length!=14 || x[13]!="1" || !ReadNum(x[1],out fps) || !ReadNum(x[3],out draw) ||
                    !ReadNum(x[6],out p95) || !ReadNum(x[9],out jitter)) continue;
                old.Add(new Window{Draws=draw,Fps=fps,P95=p95,Jitter=jitter});
            }
            line("");line("WZGLĘDEM PIERWSZEJ SESJI   /   ta sama klasa złożoności, trasy mogą być różne");
            for(int i=0;i<3;i++) {
                var a=Bucket(old,i);var b=Bucket(scene,i);
                if(a.Count<5 || b.Count<5) { line(Buckets[i]+"   poniżej 5 próbek, pomijam"); continue; }
                line(Buckets[i]+"   FPS "+Ratio(Median(b.Select(w=>w.Fps)),Median(a.Select(w=>w.Fps)))+
                    "     P95 "+Ratio(Median(b.Select(w=>w.P95)),Median(a.Select(w=>w.P95)))+
                    "     Δ "+Ratio(Median(b.Select(w=>w.Jitter)),Median(a.Select(w=>w.Jitter))));
            }
        }
        if(evidence.Count>0) { line(""); line("WYBRANE WPISY VODKI"); foreach(var s in evidence.Take(20)) line(s); }
        if(tag!="baseline") WriteAtomic(prefix+".csv",csv.ToString());
        string file=tag=="baseline" ? Path.Combine(dir,"baseline.txt") : prefix+".txt";
        if(tag!="baseline" || !File.Exists(file)) WriteAtomic(file,report.ToString());
        Console.WriteLine("Raport   "+file);
    }
    static bool ReadNum(string text,out double d) { return Double.TryParse(text,NumberStyles.Float,Inv,out d); }

    [STAThread]
    static int Main(string[] args) {
        try {
            if(args.Length==2 && (args[0]=="--bench" || args[0]=="--end"))return Session(args[0],args[1]);
            string root=AppDomain.CurrentDomain.BaseDirectory;
            string logDir=Path.GetFullPath(Path.Combine(Environment.GetEnvironmentVariable("FUN_VODKA_ROOT") ?? Path.Combine(root,"vodka"),@"app\logs"));
            string dir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),@"gtv-6.1\Raporty");
            string tag=args.Length==1 && args[0]=="--baseline" ? "baseline" : "session";
            string profile=tag=="baseline" ? "Punkt odniesienia · poprzedni profil" :
                ((Environment.GetEnvironmentVariable("GTAVIPROFILE")??"bez identyfikatora")+"   "+
                Environment.GetEnvironmentVariable("LARP_FRAME_GENERATOR")+" "+Environment.GetEnvironmentVariable("LARP_FRAME_GENERATION")+
                "   CPU "+Environment.GetEnvironmentVariable("LARP_SUBRENDER_WORKERS")+"/"+Environment.GetEnvironmentVariable("LARP_THIN_THREADS"));
            if(args.Length==3 && args[0]=="--test") { logDir=args[1]; dir=args[2]; }
            var analysis=new DriveReport();
            analysis.Read(Path.Combine(logDir,"play.err.log"));
            analysis.Save(logDir,dir,profile,tag);
            return 0;
        } catch(Exception ex) {
            Console.Error.WriteLine("Nie zapisano raportu. "+ex.Message);
            return 1;
        }
    }
}
