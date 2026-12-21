using System;
using System.IO;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

// Only the unelevated reporter prepares or changes game data.
internal static class TrialMenu {
    internal const string Order="DRAWSXM34D";
#if TRIAL_TEST
    internal static readonly string Root=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"fake-reports");
#else
    internal static readonly string Root=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),@"gtv-6.1\Raporty\Testy");
#endif
    internal static string Id, Action;
    internal static DateTime Started;
    internal static string Current {get{return Path.Combine(Root,"seria.txt");}}
    internal static bool ValidId(string s){return Regex.IsMatch(s,@"\A\d{8}-\d{6}-[a-f0-9]{6}\z");}
    internal static string Folder(string id){
        if(!ValidId(id)) throw new InvalidDataException("Błędny identyfikator testu.");
        return Path.Combine(Root,id);
    }
    internal static bool Load(DateTime utc) {
        Id=null;
        if(!File.Exists(Current)) return false;
        string[] lines=File.ReadAllLines(Current);
        if(lines.Length!=2 || !ValidId(lines[0])) throw new InvalidDataException("Niepoprawny stan serii.");
        Started=new DateTime(long.Parse(lines[1],CultureInfo.InvariantCulture),DateTimeKind.Utc);
        if(utc<Started || utc>=Started.AddHours(3)) return false;
        Id=lines[0];return true;
    }
    internal static char Choose(bool active) {
        if(Console.IsInputRedirected) throw new InvalidOperationException("Test wymaga wyboru w konsoli.");
        string plan=active ? Path.Combine(Folder(Id),"plan.txt") : "";
        string[] info=File.Exists(plan)?File.ReadAllLines(plan):new string[0];
        char next=info.Length>0 && info[0].Length==1 && Order.IndexOf(info[0][0])>=0 ? info[0][0] : 'D';
        Console.WriteLine("\n  TEST TRASY   /   "+(active?"do "+Started.AddHours(3).ToLocalTime().ToString("HH:mm")+"   "+Id:"3 godziny od startu pierwszej próby"));
        Console.WriteLine("  Postęp w teście jest tymczasowy. Wyjściowy stan gry pozostaje bez zmian.");
        Console.WriteLine("  D  6/6 demand    R  poprzedni CPU    A  above    W  8/4    S  streaming");
        Console.WriteLine("  X  XeSS 2x   M  DLSS 2x   3  DLSS 3x   4  DLSS 4x   (próby FG)");
        foreach(var s in info) if(s.Length>1) Console.WriteLine("  "+s);
        Console.WriteLine("\n  Wsiądź i stój do napisu RUSZAJ. Pomiar zacznie się sam po ruszeniu.");
        Console.WriteLine("  Jedź 3–5 min. Wysiądź, idź 3:30 i wyjdź z gry po napisie KONIEC.");
        Console.WriteLine("  Pierwsze pełne D ustala trasę. Panel widać najlepiej w oknie bez ramek.");
        Console.WriteLine("  Enter = "+next+"    Esc = zamknij"+(active?"    N = zakończ serię i zamknij":""));
        while(true){
            var key=Console.ReadKey(true);
            if(key.Key==ConsoleKey.Escape) return '\0';
            char c=key.Key==ConsoleKey.Enter ? next : char.ToUpperInvariant(key.KeyChar);
            if(active && c=='N') { Action="end "+Id; return '\0'; }
            if(Order.IndexOf(c)<0) continue;
            if(c!='D' && (!active || !File.Exists(Path.Combine(Folder(Id),"wzorzec.txt")))){
                Console.WriteLine("  Najpierw ukończ próbę D.");continue;
            }
            Action=active?Id:"new";return c;
        }
    }
}
