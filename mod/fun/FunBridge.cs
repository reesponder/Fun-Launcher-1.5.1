using System;
using System.Diagnostics;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Threading;
using System.Windows.Forms;
using DoorBreachExpansion;

internal sealed partial class DoorBreach
{
    // Private application-to-application mailbox. Only one action can be pending.
    private readonly int funOwner;
    private Process funProcess;
    private MemoryMappedFile funMapping;
    private MemoryMappedViewAccessor fun;
    private CrewMusic crewMusic;
    private uint linkStarted;
    private long linkGeneration;
    private FeatureToggle[] controls;
    private static bool IsVodka(int pid)
    {
        try
        {
            using (var p = Process.GetProcessById(pid))
                return !p.HasExited && string.Equals(p.ProcessName, "vodka", StringComparison.OrdinalIgnoreCase);
        }
        catch (Exception) { return false; }
    }
    private static void LogBridgeError(Exception ex)
    {
        try { File.AppendAllText(Path.Combine(Path.GetDirectoryName(StoryDatabase()), "Fun.log"),
            DateTime.Now.ToString("s") + " " + ex.Message + Environment.NewLine); }
        catch (Exception) { }
    }
    protected override void SetVisibleCore(bool visible)
    {
        if (funOwner != 0 && visible)
        {
            if (!IsHandleCreated) CreateHandle();
            visible = false;
        }
        base.SetVisibleCore(visible);
    }
    private void StartFunBridge()
    {
        if (funOwner != 0) funProcess = Process.GetProcessById(funOwner);
        controls = new[] { enabled, melee, scanner, properties, vehicles, contacts, ammo };
        funMapping = MemoryMappedFile.CreateOrOpen(@"Local\StoryFun.Controls.2", 52);
        fun = funMapping.CreateViewAccessor(0, 52, MemoryMappedFileAccess.ReadWrite);
        fun.Write(0, 0u);
        fun.Write(4, funOwner);
        fun.Write(20, fun.ReadUInt32(16));
        fun.Write(24, 0);
        fun.Write(28, 0);
        fun.Write(44, 0);
        fun.Write(48, 0);
        crewMusic = new CrewMusic(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Audio"), LogBridgeError);
        heartbeat.Tick += BridgeTick;
        BridgeTick(this, EventArgs.Empty);
    }
    private void StopFunBridge()
    {
        heartbeat.Tick -= BridgeTick;
        if (crewMusic != null) { crewMusic.Dispose(); crewMusic = null; }
        if (fun != null) { fun.Write(0, 0u); fun.Dispose(); fun = null; }
        if (funMapping != null) funMapping.Dispose();
        if (funProcess != null) funProcess.Dispose();
    }
    private void BridgeTick(object sender, EventArgs args)
    {
        if (funProcess != null && funProcess.HasExited) { Close(); return; }
        var now = GetTickCount();
        int pid = view.ReadInt32(GamePidOffset);
        bool connected = pid > 0 && (funOwner == 0 || pid == funOwner) && view.ReadUInt32(8) != 0;
        crewMusic.Update(connected ? fun.ReadInt32(44) : 0, now, fun.ReadInt32(48));
        var state = connected ? ExpansionStatus.Read(pid) : null;
        uint seq = fun.ReadUInt32(16);
        bool pending = seq != fun.ReadUInt32(20);
        int status = fun.ReadInt32(24);
        if (pending)
        {
            Thread.MemoryBarrier();
            int cmd = fun.ReadInt32(12);
            status = 2;
            if (connected && pid == fun.ReadInt32(32) && unchecked(now - fun.ReadUInt32(36)) < 3000)
            {
                if (cmd >= 11 && cmd <= 13)
                {
                    int slot = CommandOffset + (cmd-11) * CommandStride;
                    uint done = view.ReadUInt32(slot+4);
                    if (view.ReadUInt32(slot)==done) { view.Write(slot,unchecked(done+1)); status=3; }
                    else status=4;
                }
                else if (cmd == 14) { ammo.Checked = !ammo.Checked; status=1; }
                else if (cmd == 15)
                {
                    uint done=view.ReadUInt32(AmmoCommand+4);
                    if (view.ReadUInt32(AmmoCommand)==done)
                    {
                        ammo.Checked=true;
                        lastRefill=unchecked(done+1);
                        refillTime=now;
                        view.Write(AmmoCommand,lastRefill);
                        status=3;
                    }
                    else status=4;
                }
                else if (cmd >= 1 && cmd <= 6)
                {
                    var toggle = controls[cmd-1];
                    toggle.Checked = !toggle.Checked;
                    status = 1;
                }
                else if (cmd == 7)
                {
                    const int offset = CommandOffset + CashSlot * CommandStride;
                    uint done = view.ReadUInt32(offset+4);
                    if (view.ReadUInt32(offset) == done)
                    {
                        view.Write(offset, unchecked(done+1));
                        status = 3;
                    }
                    else status = 4;
                }
                else if (cmd == 8 && state != null && state.Lineage == 2 && state.Generation > 0 && linkStarted == 0)
                {
                    linkStarted = now;
                    linkGeneration = state.Generation;
                    status = 5;
                }
            }
        }
        if (linkStarted != 0)
        {
            if (!connected || state == null || state.Generation != linkGeneration ||
                unchecked(now - linkStarted) > 90000) { status = 2; linkStarted = 0; }
            else if (state.CanBind(now))
            {
                linkStarted = 0;
                BindActiveSave(this, EventArgs.Empty);
            }
        }
        int flags = 0;
        for (int i=0; i<controls.Length; i++) if (controls[i].Checked) flags |= 1 << i;
        fun.Write(8,flags);
        fun.Write(24,status);
        fun.Write(28,state == null ? 0 : state.Lineage);
        fun.Write(40,connected ? pid : 0);
        Thread.MemoryBarrier();
        if (pending) fun.Write(20,seq);
        fun.Write(0,now);
    }
}
