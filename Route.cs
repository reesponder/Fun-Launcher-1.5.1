using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Drawing;
using System.Windows.Forms;
using System.Diagnostics;
using System.Globalization;
using System.Text;

internal class Fix {
    public DateTime At;
    public int Mode,Minute;
    public double X,Y,Z,Yaw;
    public string Model,Sky;
    public bool Active;
    public static Fix Parse(string line) {
        string[] a=line.Trim().Split(';');
        if(a.Length!=10 && a.Length!=11) throw new InvalidDataException("Niepełna próbka trasy.");
        return new Fix{At=DateTime.FromFileTimeUtc(long.Parse(a[0])), Mode=int.Parse(a[1]), Model=a[2],
            X=long.Parse(a[3])/1000d,Y=long.Parse(a[4])/1000d,Z=long.Parse(a[5])/1000d,Yaw=long.Parse(a[6])/1000d,
            Minute=int.Parse(a[7]), Sky=a[8], Active=a[9]=="1"};
    }
    public double Dist(Fix b) {
        return Math.Sqrt((X-b.X)*(X-b.X)+(Y-b.Y)*(Y-b.Y)+(Z-b.Z)*(Z-b.Z));
    }
    public string Pos { get {return String.Format(CultureInfo.InvariantCulture,"{0:0.0}, {1:0.0}, {2:0.0}",X,Y,Z);} }
    public double Bearing(Fix b) {return Math.Abs(Math.IEEERemainder(Yaw-b.Yaw,Math.PI*2))*180/Math.PI;}
}
internal sealed class Route {
    internal const int WalkSeconds=210;
    internal readonly List<Fix> Drive=new List<Fix>(),Walk=new List<Fix>();
    internal readonly List<string> Issues=new List<string>();
    internal readonly Route Ref;
    internal Fix Start,Exit,End,Last;
    internal string Status="Ładowanie świata", Note="Wsiądź do auta i poczekaj na RUSZAJ";
    internal DateTime FirstWorld;
    Fix stopped,readyAt,lastStill;
    readonly List<Fix> rolling=new List<Fix>();
    internal bool Ready { get {return readyAt!=null && Start==null;} }
    internal double Progress;
    DateTime lastActive;
    Fix pendingExit;
    internal Route(Route reference) { Ref=reference; }
    internal double DriveTime {get{return (Exit.At-Start.At).TotalSeconds;}}
    internal bool Done { get{return End!=null;} }
    static string Time(double seconds) {return TimeSpan.FromSeconds(Math.Max(0,seconds)).ToString(@"mm\:ss");}
    internal void Flag(string msg) { if(!Issues.Contains(msg)) Issues.Add(msg); }
    static double Length(List<Fix> route) {
        double d=0; for(int i=1;i<route.Count;i++) d+=route[i-1].Dist(route[i]);return d;
    }
    // Sample by distance travelled in order. A long red light doesn't shift every
    // later comparison, but taking a parallel road or a shortcut still shows up.
    static Fix[] Resample(List<Fix> points) {
        var result=new Fix[101]; int j=1; double sum=0,len=Length(points);
        for(int i=0;i<=100;i++) {
            double at=len*i/100;
            while(j<points.Count-1 && sum+points[j-1].Dist(points[j])<at) {
                sum+=points[j-1].Dist(points[j]); j++;
            }
            Fix a=points[j-1],b=points[j];
            double t=Math.Max(0,Math.Min(1,(at-sum)/Math.Max(0.001,a.Dist(b))));
            result[i]=new Fix { X=a.X+t*(b.X-a.X),Y=a.Y+t*(b.Y-a.Y),Z=a.Z+t*(b.Z-a.Z) };
        }
        return result;
    }
    static double Error90(List<Fix> a,List<Fix> b) {
        return Resample(a).Zip(Resample(b),(x,y)=>x.Dist(y)).OrderBy(v=>v).ElementAt(90);
    }
    public string Summary() {
        var s=new StringBuilder();
        if(Start==null) return Last==null?"Brak danych VISE.":"Nie odnotowano ruszenia z punktu A. "+Note;
        s.AppendLine("A   "+Start.Pos+"   model "+Start.Model+"   minuta dnia "+Start.Minute+"   pogoda "+Start.Sky);
        if(Start.Minute<0 || Start.Sky=="00000000" || (Ref!=null && (Ref.Start.Minute<0 || Ref.Start.Sky=="00000000")))
            s.AppendLine("Uwaga   czas lub pogoda nie zostały potwierdzone. Sprawdź warunki wizualnie.");
        if(Exit==null)return s.AppendLine("Brak potwierdzonego wyjścia z auta.").ToString();
        s.AppendLine("B   "+Exit.Pos+"   "+Time(DriveTime)+"   "+Length(Drive).ToString("0")+" m");
        if(!Done) return s.AppendLine("Niedokończony spacer.").ToString();
        s.AppendLine("C   "+End.Pos+"   03:30   "+Length(Walk).ToString("0")+" m");
        if(Ref!=null && Walk.Count>1 && Drive.Count>1){
            s.AppendFormat("Odchylenie w metrach    A {0:F1}    B {1:F1}    C {2:F1}\r\n", Start.Dist(Ref.Start),Exit.Dist(Ref.Exit),End.Dist(Ref.End));
            s.AppendFormat("Odchylenie P90    jazda {0:F1} m   spacer {1:F1} m\r\n",Error90(Drive,Ref.Drive),Error90(Walk,Ref.Walk));
        }
        return s.ToString();
    }
    void ResetStart(){
        stopped=readyAt=lastStill=null;
        rolling.Clear();
        Progress=0;
    }
    // Compare the parked car with A. During acceleration the latest fix can
    // already be outside the start circle. Keep the final stationary timestamp.
    bool Depart(Fix f,Fix prev,double dt) {
        Status="Przygotowanie";
        Progress=0;
        if(!f.Active || f.Mode!=1){
            ResetStart();
            Note=!f.Active?"Wróć do widoku rozgrywki":"Usiądź za kierownicą";
            return false;
        }
        if(prev==null || !prev.Active || prev.Mode!=1 || prev.Model!=f.Model || dt<=0 || dt>1.5 ||
            f.Dist(prev)>Math.Max(20,dt*70)) ResetStart();
        if(Ready){
            double moved=f.Dist(readyAt);
            if(moved>=3.0 && (f.At-lastStill.At).TotalSeconds<=5){
                Start=lastStill;
                Drive.Add(Start);
                Drive.AddRange(rolling);
                ResetStart();
                return true;
            }
            if(moved>0.45 && (f.At-lastStill.At).TotalSeconds<=5){
                rolling.Add(f);
                Status="RUSZAJ";Note="Pomiar włączy się po 3 m";
                Progress=1;
                return false;
            }
            if(moved>0.45)ResetStart();
        }
        if(Ref!=null){
            Fix a=Ref.Start;
            if(f.Model!=a.Model){ResetStart();Note="Wybierz ten sam model auta co w D";return false;}
            if(f.Dist(a)>4){ResetStart();Note="Do A "+f.Dist(a).ToString("0")+" m   ΔX "+(a.X-f.X).ToString("0")+"   ΔY "+(a.Y-f.Y).ToString("0");return false;}
            if(f.Bearing(a)>15){ResetStart();Note="Obróć auto o "+f.Bearing(a).ToString("0")+"° do kierunku z D";return false;}
        }
        if(stopped==null || stopped.Dist(f)>0.45 || stopped.Bearing(f)>6){
            ResetStart();stopped=f;
        }
        double warm=(f.At-FirstWorld).TotalSeconds;
        double still=(f.At-stopped.At).TotalSeconds;
        if(warm<30){
            Status="Rozgrzewka    "+Math.Ceiling(30-warm)+" s";
            Note="Pozostań na postoju";Progress=warm/30;return false;
        }
        if(still<2){
            Status="Zatrzymaj auto";
            Note="Poczekaj "+Math.Ceiling(2-still)+" s w miejscu startu";
            Progress=still/2;return false;
        }
        if(readyAt==null)readyAt=f;
        lastStill=f;rolling.Clear();
        Status="RUSZAJ";Note=Ref==null?"Start automatyczny po 3 m":"Punkt A zgodny z D. Start po 3 m";
        Progress=1;return false;
    }
    internal void Step(Fix f) {
        if(Done)return;
        Fix prev=Last;Last=f;
        double dt=prev==null?0:(f.At-prev.At).TotalSeconds;
        if(f.Active)lastActive=f.At;
        if(Start==null) {
            if(f.Active && FirstWorld==default(DateTime)) FirstWorld=f.At;
            if(!Depart(f,prev,dt))return;
            if(Ref!=null) {
                if(Start.Minute>=0 && Ref.Start.Minute>=0) {
                    if(Math.Abs(Math.IEEERemainder(Start.Minute-Ref.Start.Minute,1440))>20)Flag("różnica czasu gry >20 min");
                }
                if(Start.Sky!="00000000" && Ref.Start.Sky!="00000000" && Start.Sky!=Ref.Start.Sky)Flag("inna pogoda startowa");
            }
        } else {
            if(dt<=0 || dt>3) Flag("przerwa w telemetrii >3 s lub zmiana zegara");
            if((f.At-lastActive).TotalSeconds>3)Flag("utrata fokusu lub kamery przez ponad 3 s");
        }
        if(Exit==null && f.Mode==1) {
            pendingExit=null;
            if(f.Model!=Start.Model) Flag("zmiana auta");
            double elapsed=(f.At-Start.At).TotalSeconds;
            Drive.Add(f);Status="JAZDA    "+Time(elapsed);
            Progress=elapsed/(Ref==null?180.0:Ref.DriveTime);
            Note=Ref==null?"Wysiądź w punkcie B po 3–5 min":"Do punktu B   "+f.Dist(Ref.Exit).ToString("0")+" m   /   cel "+Time(Ref.DriveTime);
            return;
        }
        if(Exit==null) {
            // Some exit animations briefly report a passenger or a missing seat.
            // Require a second on foot, keeping the timestamp of the first fix.
            if(f.Mode!=0){pendingExit=null;return;}
            if(pendingExit==null)pendingExit=f;
            if((f.At-pendingExit.At).TotalSeconds<1)return;
            Exit=pendingExit; Walk.Add(Exit);
            if(DriveTime<120 || DriveTime>480 || Length(Drive)<500)Flag("jazda poza zakresem 2–8 min lub poniżej 500 m");
            if(Ref!=null) {
                if(Exit.Dist(Ref.Exit)>12)Flag("wyjście dalej niż 12 m od B");
                if(Math.Abs(DriveTime/Ref.DriveTime-1)>0.12)Flag("czas jazdy różny o ponad 12%");
                if(Drive.Count<2 || Error90(Drive,Ref.Drive)>30)Flag("inna droga autem");
            }
        }
        if(f.Mode!=0)Flag("ponowne wejście do auta lub zmiana miejsca");
        Walk.Add(f);
        double left=WalkSeconds-(f.At-Exit.At).TotalSeconds;
        Status="SPACER    "+Time(Math.Ceiling(left));Note=Ref==null?"Idź do końca odliczania":"Do punktu C   "+f.Dist(Ref.End).ToString("0")+" m";
        Progress=1-left/WalkSeconds;
        if(left>0)return;
        End=f;
        if(Length(Walk)<120 || Walk.Count<2)Flag("spacer krótszy niż 120 m");
        if(Ref!=null) {
            if(End.Dist(Ref.End)>15)Flag("koniec dalej niż 15 m od C");
            if(Walk.Count<2 || Error90(Walk,Ref.Walk)>12)Flag("inna trasa piesza");
        }
        Status=Issues.Count==0?"KONIEC":"KONIEC   /   różnice w próbie";
        Note="Wyjdź z gry przez menu";
    }
    internal static Route Load(string dir, Route reference) {
        var r=new Route(reference);string file=Path.Combine(dir,"route.csv");
        if(File.Exists(file))foreach(string line in File.ReadLines(file)) {
            if(line.Trim().Length!=0) r.Step(Fix.Parse(line));
            if(r.Done)break;
        }
        return r;
    }
    // Two scales make the walk legible even after a long highway drive.
    internal string Map() {
        var svg=new StringBuilder("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 1120 600' width='1120' height='600'>");
        svg.Append("<rect width='100%' height='100%' rx='22' fill='#112334'/><g font-family='Segoe UI, sans-serif' fill='#f1f5f9'>");
        svg.Append("<text x='32' y='49' font-size='25' font-weight='600'>Przebieg próby</text><text x='1085' y='46' text-anchor='end' font-size='16'>Współrzędne świata   ·   oś Y w górę</text>");
        for(int i=0;i<2;i++){
            var actual=i==0?Drive:Walk;
            var expected=Ref==null?new List<Fix>():(i==0?Ref.Drive:Ref.Walk);
            var both=actual.Concat(expected).ToList();
            if(both.Count==0)continue;
            double left=both.Min(p=>p.X),bottom=both.Min(p=>p.Y);
            double w=both.Max(p=>p.X)-left,h=both.Max(p=>p.Y)-bottom;
            double scale=Math.Min(440/Math.Max(1,w),338/Math.Max(1,h));
            int panel=30+i*540;
            Func<Fix,double> x=p=>panel+260+(p.X-left-w*.5)*scale;
            Func<Fix,double> y=p=>319-(p.Y-bottom-h*.5)*scale;
            string color=i==0?"#59e5cc":"#ffba72";
            svg.AppendFormat("<rect x='{0}' y='75' width='520' height='452' rx='14' fill='#1b3348'/><text x='{1}' y='110' font-size='18'>{2}   ·   {3:0} m</text>",panel,panel+22,i==0?"Jazda A – B":"Spacer B – C",Length(actual));
            foreach(var pts in new[]{expected,actual}) {
                if(pts.Count==0)continue;
                svg.Append("<polyline fill='none' stroke-linejoin='round' stroke-linecap='round' stroke='"+(pts==actual?color:"#8296ab")+"' stroke-width='"+(pts==actual?"3":"9")+"' points='");
                foreach(var p in pts)svg.AppendFormat(CultureInfo.InvariantCulture,"{0:0.0},{1:0.0} ",x(p),y(p));
                svg.Append("'/>");
            }
            foreach(var p in new[]{actual.First(),actual.Last()}) {
                svg.AppendFormat(CultureInfo.InvariantCulture,"<circle cx='{0:0.0}' cy='{1:0.0}' r='12' fill='#112334' stroke='{2}' stroke-width='2'/><text font-weight='600' text-anchor='middle' font-size='13' x='{0:0.0}' y='{3:0.0}'>{4}</text>",x(p),y(p),color,y(p)+4,(char)('A'+i+(p==actual.First()?0:1)));
            }
        }
        svg.Append("<text x='32' y='565' font-size='16'>"+(Ref==null?"Trasa tej próby":"Kolor oznacza tę próbę, szary ślad pokazuje wzorzec D")+"   ·   Każdy odcinek ma własną skalę.</text></g></svg>");
        return svg.ToString();
    }
}

// Non-activating, mouse-transparent status. Never injects graphics into the game.
internal sealed class TrialPanel:Form {
    readonly Label title=new Label(), detail=new Label();
    readonly Panel progress=new Panel();
    readonly Timer timer=new Timer{Interval=300};
    readonly Route route;
    readonly string file,profile;
    readonly Process child;
    long position;
    readonly DateTime opened=DateTime.UtcNow;
    protected override bool ShowWithoutActivation { get {return true;} }
    protected override CreateParams CreateParams {
        get {var cp=base.CreateParams;cp.ExStyle|=0x08000000|0x80|0x20|0x80000;return cp;}
    }
    internal TrialPanel(Process process,string dir,string name,Route reference) {
        child=process;route=new Route(reference);file=Path.Combine(dir,"route.csv");profile=name;
        FormBorderStyle=FormBorderStyle.None;ShowInTaskbar=false;TopMost=true;
        StartPosition=FormStartPosition.Manual;BackColor=Color.FromArgb(18,30,40);Opacity=0.93;
        var screen=Screen.PrimaryScreen.WorkingArea;
        Bounds=new Rectangle(screen.Right-400,screen.Top+14,384,76);
        title.SetBounds(15,8,360,28);detail.SetBounds(15,38,360,25);
        title.Font=new Font("Segoe UI",13,FontStyle.Bold);detail.Font=new Font("Segoe UI",10);
        title.ForeColor=Color.Aquamarine;detail.ForeColor=Color.WhiteSmoke;
        progress.SetBounds(0,72,0,4);
        Controls.Add(title);Controls.Add(detail);Controls.Add(progress);
        title.Text=profile+"    /    "+route.Status;detail.Text=route.Note;
        timer.Tick+=delegate{RefreshState();};timer.Start();
    }
    void RefreshState(){
        if(child.HasExited){timer.Stop(); Close();return;}
        try{
            if(!route.Done && File.Exists(file))using(var stream=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.ReadWrite)){
                stream.Position=position;
                byte[] block=new byte[32768];
                int n=stream.Read(block,0,block.Length),last=n==0?-1:Array.LastIndexOf(block,(byte)10,n-1,n);
                if(last>=0){
                    position+=last+1;
                    foreach(string s in Encoding.ASCII.GetString(block,0,last+1).Split('\n'))
                        if(s.Length>0) route.Step(Fix.Parse(s));
                }
            }
            string text=route.Status,info=route.Note;
            Color accent=route.Done || route.Ready ? Color.FromArgb(106,248,172) :
                route.Exit!=null ? Color.FromArgb(255,195,114) : Color.FromArgb(128,208,255);
            double fraction=Math.Max(0,Math.Min(1,route.Progress));
            if(route.Issues.Count>0){
                accent=Color.LightSalmon;
                if(!route.Done)info="Sprawdź próbę   /   "+route.Issues[0];
            }
            if(!route.Done && (DateTime.UtcNow-(route.Last==null?opened:route.Last.At)).TotalSeconds>12) {
                text="Czekam na dane z gry";info="Poczekaj na załadowanie świata i VISE";
                accent=Color.Khaki;fraction=0;
            }
            title.Text=profile+"    /    "+text;detail.Text=info;
            title.ForeColor=accent;progress.BackColor=accent;
            progress.Width=(int)(ClientSize.Width*fraction);
        } catch(Exception e) { title.Text="Brak pomiaru";detail.Text=e.Message; }
    }
    protected override void Dispose(bool disposing){if(disposing)timer.Dispose();base.Dispose(disposing);}
}
