using System;
using System.IO;
using System.Windows.Media;

// This player belongs to the hidden controller's STA UI thread.
// The game publishes its clock, so suspending the game also suspends the song.
internal sealed class CrewMusic : IDisposable
{
    private const int LimitMs = 180000;
    private const int FadeMs = 1500;
    private readonly string audioDir;
    private readonly Action<Exception> report;
    private MediaPlayer player;
    private bool cueActive, ready, playing, ended, fading;
    private uint lastAdvance, fadeStart;
    private int lastPosition;
    private double level, fadeFrom, gain, balance;
    private uint lastMix;

    internal CrewMusic(string audioDir, Action<Exception> report)
    {
        this.audioDir = audioDir;
        this.report = report;
    }

    private void Open()
    {
        try
        {
            string song = Path.Combine(audioDir, "Crew.mp3");
            if (!File.Exists(song)) throw new FileNotFoundException("Crew soundtrack unavailable.", song);
            level = 0.35;
            string settings = Path.Combine(audioDir, "Volume.txt");
            int percent;
            if (File.Exists(settings) && int.TryParse(File.ReadAllText(settings).Trim(), out percent))
                level = Math.Max(0, Math.Min(100, percent)) / 100.0;
            level *= 0.5;
            player = new MediaPlayer();
            player.Volume = 0;
            player.MediaOpened += delegate(object sender, EventArgs e) { if (sender == player) ready = true; };
            player.MediaEnded += delegate(object sender, EventArgs e) { if (sender == player) ended = true; };
            player.MediaFailed += delegate(object sender, ExceptionEventArgs e)
            {
                if (sender != player) return;
                ended = true;
                report(e.ErrorException);
            };
            player.Open(new Uri(Path.GetFullPath(song)));
        }
        catch (Exception ex) { ClosePlayer(); ended = true; report(ex); }
    }

    private void ClosePlayer()
    {
        var old = player;
        player = null;
        if (old != null) old.Close();
        ready = playing = ended = fading = false;
    }

    internal void Update(int cue, uint now, int spatial)
    {
        try { Advance(cue, now, spatial); }
        catch (Exception ex) { ClosePlayer(); ended = true; report(ex); }
    }

    private void Advance(int cue, uint now, int spatial)
    {
        if (cue < -LimitMs || cue > LimitMs) cue = 0;
        if (cue == 0)
        {
            cueActive = false;
            if (player == null) return;
            if (!ready || !playing || ended) { ClosePlayer(); return; }
            if (!fading) { fading = true; fadeStart = now; fadeFrom = player.Volume; }
            uint fadeAge = unchecked(now - fadeStart);
            if (fadeAge >= FadeMs || fadeFrom <= 0) { ClosePlayer(); return; }
            player.Volume = fadeFrom * (1 - fadeAge / (double)FadeMs);
            return;
        }

        int position = Math.Abs(cue) - 1;
        if (!cueActive || position < lastPosition)
        {
            ClosePlayer();
            cueActive = true;
            lastAdvance = now;
            lastMix = 0;
            Open();
        }
        if (position != lastPosition) lastAdvance = now;
        lastPosition = position;
        if (!ready || ended || player == null) return;
        if (cue < 0 || unchecked(now - lastAdvance) >= 400)
        {
            if (playing) { player.Pause(); playing = false; }
            return;
        }

        double error = Math.Abs(player.Position.TotalMilliseconds - position);
        if (!playing || error > 900) player.Position = TimeSpan.FromMilliseconds(position);
        double targetGain = Math.Min(1000, spatial & 0xffff) / 1000.0;
        double targetPan = spatial == 0 ? 0 : Math.Max(-1, Math.Min(1, ((spatial >> 16) - 1000) / 1000.0));
        double blend = lastMix == 0 ? 1 : 1 - Math.Exp(-unchecked(now - lastMix) / 120.0);
        lastMix = now;
        gain += (targetGain - gain) * blend;
        balance += (targetPan - balance) * blend;
        player.Balance = balance;
        player.Volume = level * gain * Math.Min(1, (LimitMs - position) / (double)FadeMs);
        if (!playing) { player.Play(); playing = true; }
    }

    public void Dispose() { ClosePlayer(); cueActive = false; }
}
