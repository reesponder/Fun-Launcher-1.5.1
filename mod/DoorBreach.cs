using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using DoorBreachExpansion;

internal sealed partial class DoorBreach : Form
{
    private const string MappingName = @"Local\GtaDoorBreach.v4";
    private const int MappingSize = 112;
    private const int GamePidOffset = 32;
    private const int CommandOffset = 36;
    private const int CommandStride = 12;
    private const int CashSlot = 3;
    private const int AmmoCommand = 84;
    private const int AmmoPools = 96, AmmoAvailable = 100, AmmoReserve = 104, AmmoReady = 108;
    private readonly MemoryMappedFile mapping;
    private readonly MemoryMappedViewAccessor view;
    private readonly System.Windows.Forms.Timer heartbeat;
    private readonly ExchangeWorker exchange;
    private readonly FeatureToggle enabled = new FeatureToggle("Force doors", "F · Open or close nearby doors") { Checked = true };
    private readonly FeatureToggle melee = new FeatureToggle("Melee activation", "React to ordinary melee hits");
    private readonly Label status = new Label { AutoSize = false };
    private readonly Label connection = new Label { TextAlign = ContentAlignment.MiddleCenter, AutoSize = false };
    private readonly Button[] commandButtons = new Button[4];
    private readonly Label[] commandLabels = new Label[4];
    private readonly FeatureToggle properties = new FeatureToggle("Properties", "Browse villas and manage ownership");
    private readonly FeatureToggle vehicles = new FeatureToggle("Vehicles", "Buy and manage your vehicles");
    private readonly FeatureToggle contacts = new FeatureToggle("Contacts", "Meet and invite contacts");
    private readonly FeatureToggle scanner = new FeatureToggle("WAiNK unlock", "U · Unlock a scanned vehicle");
    private readonly FeatureToggle ammo = new FeatureToggle("999 Ammo Capacity", "F3 · Check stock or buy at a gun shop");
    private readonly Button refill = new ToolkitButton { Text = "Refill All Ammo" };
    private readonly Label ammoStatus = ToolkitTheme.Label("", 9.5f, false, ToolkitTheme.Muted);
    private uint lastRefill;
    private uint refillTime;
    private readonly Label expansionStatus = new Label();
    private readonly Button bindSave = new ToolkitButton { Text = "Link active save" };
    private readonly Label bindingStatus = new Label();
    private bool preparingBinding;
    private Guid lastVerifiedBinding;
    private long lastVerifiedRevision = -1;

    [DllImport("kernel32.dll")]
    private static extern uint GetTickCount();

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr handle, int attribute, ref int value, int size);

    [STAThread]
    private static void Main(string[] args)
    {
        int ownerPid = 0;
        if (args.Length != 0 && (args.Length != 2 || args[0] != "--fun" ||
            !int.TryParse(args[1],out ownerPid) || ownerPid < 1)) return;
        bool created;
        using (var single = new Mutex(true, @"Local\GtaDoorBreach.Controller.v1", out created))
        {
            if (!created) return;
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            try
            {
                if (ownerPid > 0 && !IsVodka(ownerPid)) return;
                Application.Run(new DoorBreach(ownerPid));
            }
            catch (Exception error)
            {
                if (ownerPid == 0) MessageBox.Show(error.Message, "DoorBreach", MessageBoxButtons.OK, MessageBoxIcon.Error);
                else LogBridgeError(error);
            }
        }
    }

    private DoorBreach(int ownerPid)
    {
        funOwner = ownerPid;
        mapping = MemoryMappedFile.CreateOrOpen(MappingName, MappingSize, MemoryMappedFileAccess.ReadWrite);
        view = mapping.CreateViewAccessor(0, MappingSize);
        exchange = new ExchangeWorker(StoryDatabase());
        CancelQueuedCommands();
        heartbeat = new System.Windows.Forms.Timer { Interval = 240 };
        heartbeat.Tick += UpdateStatus;

        Text = "DoorBreach · GTA VI Story Toolkit";
        Font = new Font("Segoe UI", 10f);
        BackColor = ToolkitTheme.Window;
        ForeColor = ToolkitTheme.Text;
        ClientSize = new Size(786, 742);
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        BuildLayout();
        bindSave.Click += BindActiveSave;
        properties.CheckedChanged += UpdateStatus;
        vehicles.CheckedChanged += UpdateStatus;
        contacts.CheckedChanged += UpdateStatus;
        scanner.CheckedChanged += UpdateStatus;
        enabled.CheckedChanged += UpdateStatus;
        melee.CheckedChanged += UpdateStatus;
        ammo.CheckedChanged += delegate
        {
            if (!ammo.Checked) CancelRefill();
            UpdateStatus(this, EventArgs.Empty);
        };
        refill.Click += delegate
        {
            ammo.Checked = true;
            uint done = view.ReadUInt32(AmmoCommand + 4);
            if (view.ReadUInt32(AmmoCommand) == done)
            {
                lastRefill = unchecked(done + 1);
                refillTime = GetTickCount();
                view.Write(AmmoCommand, lastRefill);
            }
            UpdateStatus(this, EventArgs.Empty);
        };
        UpdateStatus(this, EventArgs.Empty);
        StartFunBridge();
        heartbeat.Start();
    }

    protected override void OnHandleCreated(EventArgs args)
    {
        base.OnHandleCreated(args);
        int dark = 1;
        if (DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int)) != 0)
            DwmSetWindowAttribute(Handle, 19, ref dark, sizeof(int));
    }

    private void BuildLayout()
    {
        SuspendLayout();
        var title = ToolkitTheme.Label("DoorBreach", 25f, true, ToolkitTheme.Text);
        title.SetBounds(24, 19, 356, 39);
        var subtitle = ToolkitTheme.Label("GTA VI  /  Story Mode", 10f, false, ToolkitTheme.Muted);
        subtitle.SetBounds(27, 62, 350, 22);
        connection.SetBounds(564, 29, 198, 35);
        connection.Font = ToolkitTheme.Font(10f, true);
        var version = ToolkitTheme.Label("Game build 1.0.2.1  ·  VODKA 0.7.5", 9f, false, ToolkitTheme.Muted);
        version.TextAlign = ContentAlignment.MiddleRight;
        version.SetBounds(478, 66, 284, 20);
        Controls.AddRange(new Control[] { title, subtitle, connection, version });

        var features = new ToolkitCard();
        features.SetBounds(24, 100, 350, 472);
        AddHeading(features, "World controls", 16, 13);
        AddToggle(features, enabled, 44);
        AddToggle(features, melee, 100);
        AddToggle(features, scanner, 156);
        var divider = new Panel { BackColor = ToolkitTheme.Border, Location = new Point(16, 219), Size = new Size(318, 1) };
        features.Controls.Add(divider);
        AddHeading(features, "Story modules", 16, 230);
        AddToggle(features, properties, 261);
        AddToggle(features, vehicles, 317);
        AddToggle(features, contacts, 373);
        var help = ToolkitTheme.Label("Open Key Lento on the in-game phone.", 9.5f, false, ToolkitTheme.Muted);
        help.SetBounds(16, 438, 318, 22);
        features.Controls.Add(help);

        var actions = new ToolkitCard();
        actions.SetBounds(390, 100, 372, 250);
        AddHeading(actions, "Quick actions", 16, 13);
        var description = ToolkitTheme.Label("Queue an action, then return to the game.", 9.5f, false, ToolkitTheme.Muted);
        description.SetBounds(16, 41, 338, 19);
        actions.Controls.Add(description);
        AddCommandButton(actions, 0, "Place sledgehammer", 16, 66);
        AddCommandButton(actions, 1, "Place Duke 556", 192, 66);
        AddCommandButton(actions, 2, "Place hunting knife", 16, 151);
        AddCommandButton(actions, CashSlot, "Add $2,505", 192, 151);

        var profile = new ToolkitCard();
        profile.SetBounds(390, 363, 372, 209);
        AddHeading(profile, "Story profile", 16, 13);
        expansionStatus.Font = ToolkitTheme.Font(9.5f, false);
        expansionStatus.ForeColor = ToolkitTheme.Text;
        expansionStatus.SetBounds(16, 44, 340, 76);
        ToolkitTheme.StyleButton(bindSave, true);
        bindSave.SetBounds(16, 120, 166, 33);
        bindingStatus.Font = ToolkitTheme.Font(9.5f, false);
        bindingStatus.ForeColor = ToolkitTheme.Muted;
        bindingStatus.SetBounds(16, 158, 340, 43);
        profile.Controls.AddRange(new Control[] { expansionStatus, bindSave, bindingStatus });

        var ammunition = new ToolkitCard();
        ammunition.SetBounds(24, 586, 738, 78);
        AddToggle(ammunition, ammo, 13);
        ToolkitTheme.StyleButton(refill, true);
        refill.SetBounds(558, 16, 164, 46);
        ammoStatus.SetBounds(362, 8, 188, 62);
        ammunition.Controls.AddRange(new Control[] { refill, ammoStatus });

        var footer = new ToolkitCard();
        footer.SetBounds(24, 678, 738, 46);
        var footerTitle = ToolkitTheme.Label("Door status", 10f, true, ToolkitTheme.Muted);
        footerTitle.SetBounds(15, 11, 99, 24);
        status.Font = ToolkitTheme.Font(10f, false);
        status.ForeColor = ToolkitTheme.Text;
        status.SetBounds(118, 7, 603, 32);
        footer.Controls.AddRange(new Control[] { footerTitle, status });
        Controls.AddRange(new Control[] { features, actions, profile, ammunition, footer });
        ResumeLayout(false);
    }

    private static void AddHeading(Control parent, string text, int x, int y)
    {
        var heading = ToolkitTheme.Label(text, 13f, true, ToolkitTheme.Text);
        heading.SetBounds(x, y, parent.Width - x - 16, 26);
        parent.Controls.Add(heading);
    }

    private static void AddToggle(Control parent, FeatureToggle control, int y)
    {
        control.SetBounds(16, y, 318, 52);
        parent.Controls.Add(control);
    }

    private void AddCommandButton(Control parent, int slot, string text, int x, int y)
    {
        var button = new ToolkitButton { Text = text, Location = new Point(x, y), Size = new Size(164, 47) };
        ToolkitTheme.StyleButton(button, slot == CashSlot);
        var label = ToolkitTheme.Label("", 9f, false, ToolkitTheme.Muted);
        label.Location = new Point(x, y + 50);
        label.Size = new Size(164, 34);
        commandButtons[slot] = button;
        commandLabels[slot] = label;
        button.Click += delegate
        {
            int offset = CommandOffset + slot * CommandStride;
            uint done = view.ReadUInt32(offset + 4);
            if (view.ReadUInt32(offset) == done)
                view.Write(offset, unchecked(done + 1));
            UpdateStatus(this, EventArgs.Empty);
        };
        parent.Controls.AddRange(new Control[] { button, label });
    }

    private void CancelQueuedCommands()
    {
        CancelRefill();
        for (int slot = 0; slot < commandButtons.Length; ++slot)
        {
            int offset = CommandOffset + slot * CommandStride;
            view.Write(offset, view.ReadUInt32(offset + 4));
        }
    }

    private void CancelRefill()
    {
        view.Write(AmmoCommand, view.ReadUInt32(AmmoCommand + 4));
        lastRefill = 0;
    }

    private void UpdateAmmo(bool connected, uint now)
    {
        uint done = view.ReadUInt32(AmmoCommand + 4);
        bool queued = done != view.ReadUInt32(AmmoCommand);
        refill.Enabled = connected && !queued;
        string text = "Refill enables the reserve.\r\nNo cash required.";
        if (!connected) text = "Waiting for game.";
        else if (queued) text = "Queued. Return to play.";
        else if (ammo.Checked)
        {
            int pools = view.ReadInt32(AmmoPools);
            int held = view.ReadInt32(AmmoAvailable);
            int reserve = view.ReadInt32(AmmoReserve);
            if (view.ReadInt32(AmmoReady) == 0) text = "Load a story save and return to play.";
            else if (pools == 0) text = "No ammo types found.";
            else if (pools > 1 && held + reserve == pools * 999)
                text = string.Format("{0} types · 999 each\r\n{1} in reserve", pools, reserve);
            else text = string.Format("{0} / {1} total\r\n{2} in reserve", held + reserve, pools * 999, reserve);
            if (lastRefill != 0 && done == lastRefill && unchecked(now - refillTime) < 12000)
            {
                switch (view.ReadInt32(AmmoCommand + 8))
                {
                    case 1: text = "Refilled\r\n" + text; break;
                    case 2: text = "Partial refill\r\n" + text; break;
                    case 3: text = "No ammo types found."; break;
                    case 4: text = "Inventory or save unavailable. Try again."; break;
                    case 5: text = "Refill cancelled."; break;
                }
            }
        }
        if (ammoStatus.Text != text) ammoStatus.Text = text;
    }

    private bool CurrentGameIsRunning()
    {
        int pid = view.ReadInt32(GamePidOffset);
        if (pid <= 0) return false;
        try
        {
            using (Process game = Process.GetProcessById(pid))
                return !game.HasExited && string.Equals(game.ProcessName, "vodka", StringComparison.OrdinalIgnoreCase);
        }
        catch (ArgumentException) { return false; }
        catch (InvalidOperationException) { return false; }
    }

    private void UpdateCommandButtons(bool gameRunning)
    {
        for (int slot = 0; slot < commandButtons.Length; ++slot)
        {
            int offset = CommandOffset + slot * CommandStride;
            uint done = view.ReadUInt32(offset + 4);
            bool queued = view.ReadUInt32(offset) != done;
            commandButtons[slot].Enabled = gameRunning && !queued;
            string message = "";
            if (gameRunning && queued)
                message = slot == CashSlot ? "Queued. Return to the game." : "Queued. Return to the game on foot.";
            else if (gameRunning && done != 0)
            {
                switch (view.ReadInt32(offset + 8))
                {
                    case 1: message = "Item placed nearby."; break;
                    case 2: message = "No clear space nearby."; break;
                    case 3: message = "Item could not be placed."; break;
                    case 4: message = "Added $2,505 to your wallet."; break;
                    case 5: message = "Would exceed the $20,000 wallet limit."; break;
                    case 6: message = "Wallet unavailable."; break;
                }
            }
            if (commandLabels[slot].Text != message) commandLabels[slot].Text = message;
        }
    }

    private void UpdateStatus(object sender, EventArgs args)
    {
        uint now = GetTickCount();
        int options = (enabled.Checked ? 1 : 0) | (melee.Checked ? 2 : 0) |
            (scanner.Checked ? 4 : 0) | (ammo.Checked ? 8 : 0);
        view.Write(4, options);
        view.Write(0, now);
        uint lastGameTick = view.ReadUInt32(8);
        bool ticking = lastGameTick != 0 && unchecked(now - lastGameTick) < 2100;
        bool gameRunning = ticking || CurrentGameIsRunning();
        int doorState = view.ReadInt32(12);
        string connectionText = ticking && doorState == 11 ? "UNSUPPORTED BUILD" : ticking ? "●  CONNECTED" :
            gameRunning ? "●  PAUSED / LOADING" : "○  WAITING FOR GAME";
        Color connectionColor = ticking && doorState == 11 ? ToolkitTheme.Error : ticking ? ToolkitTheme.Accent :
            gameRunning ? ToolkitTheme.Warning : ToolkitTheme.Muted;
        if (connection.Text != connectionText)
        {
            connection.Text = connectionText;
            connection.ForeColor = connectionColor;
            connection.BackColor = ToolkitTheme.Mix(connectionColor, ToolkitTheme.Window, .13f);
        }
        string message = "Waiting for VODKA and the game plugin.";
        if (gameRunning && !ticking) message = "Game paused or loading. Quick actions can still be queued.";
        if (ticking)
        {
            switch (doorState)
            {
                case 1: message = "Ready. Approach a door in-game."; break;
                case 2: message = enabled.Checked ? "Connecting to the game…" : "Door access disabled."; break;
                case 3: message = "Move closer and face the door."; break;
                case 4: message = "Door access is available on foot."; break;
                case 5: message = "Unlocking door…"; break;
                case 6: message = "Opening door…"; break;
                case 7: message = "Door opened."; break;
                case 8: message = "Door remained closed."; break;
                case 9: message = "Door is no longer available."; break;
                case 10: message = "The game rejected the request."; break;
                case 11: message = "Unsupported game build. Version 1.0.2.1 is required."; break;
                case 12: message = "Door in range. Press F in-game."; break;
                case 13: message = "Restoring door state…"; break;
                case 14: message = "Door closed."; break;
            }
        }
        if (!enabled.Checked && message != "Restoring door state…")
            message = "Door access disabled.";
        if (status.Text != message) status.Text = message;
        UpdateCommandButtons(gameRunning && doorState != 11);
        UpdateAmmo(gameRunning && doorState != 11, now);
        int modules = (properties.Checked ? 1 : 0) | (vehicles.Checked ? 2 : 0) | (contacts.Checked ? 4 : 0);
        exchange.Configure(gameRunning ? view.ReadInt32(GamePidOffset) : 0, modules);
        if (expansionStatus.Visible)
        {
            var frame = ExpansionStatus.Read(view.ReadInt32(GamePidOffset));
            expansionStatus.Text = (modules == 0 ? "Story modules disabled" : exchange.Status) + "\r\n" +
                (frame == null ? "Waiting for game data." : frame.Describe(now));
            bindSave.Enabled = !preparingBinding && frame != null && frame.CanBind(now);
            if (frame != null && frame.Lineage == 3 && frame.IsFresh(now) &&
                (frame.Binding != lastVerifiedBinding || frame.Revision != lastVerifiedRevision))
            {
                lastVerifiedBinding = frame.Binding;
                lastVerifiedRevision = frame.Revision;
                VerifyBinding(frame);
            }
            else if (!preparingBinding && frame != null && frame.CommandState == 3 && frame.CommandResult > 1 &&
                     bindingStatus.Text == "Save link queued. Return to the game.")
                bindingStatus.Text = "Save changed or is unavailable. The link was not saved.";
        }
    }

    private static string StoryDatabase()
    {
        string directory = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "DoorBreach", "Expansion");
        Directory.CreateDirectory(directory);
        return Path.Combine(directory, "story.sqlite3");
    }

    private async void BindActiveSave(object sender, EventArgs args)
    {
        var old = ExpansionStatus.Read(view.ReadInt32(GamePidOffset));
        if (preparingBinding || old == null || !old.CanBind(GetTickCount())) return;
        preparingBinding = true;
        bindingStatus.Text = "Preparing save link…";
        try
        {
            var ids = await Task.Run(delegate
            {
                using (var store = new ExpansionStore(StoryDatabase())) return store.BootstrapProfile("1.0.2.1");
            });
            if (IsDisposed || Disposing) return;
            if (ids == null)
            {
                bindingStatus.Text = "A profile is already linked. Load its save to reconnect.";
                return;
            }
            using (var process = Process.GetCurrentProcess())
            {
                bool queued = ExpansionStatus.QueueBinding(old, ids, process.Id, GetTickCount());
                bindingStatus.Text = queued ? "Save link queued. Return to the game."
                    : "The save changed during preparation. Try again.";
            }
        }
        catch (Exception error) { if (!IsDisposed) bindingStatus.Text = "Mod database error. " + error.Message; }
        finally { preparingBinding = false; }
    }

    private async void VerifyBinding(ExpansionFrame frame)
    {
        try
        {
            bool known = await Task.Run(delegate
            {
                using (var store = new ExpansionStore(StoryDatabase()))
                    return store.ConfirmProfile(frame.Profile, frame.Binding, frame.Revision);
            });
            if (IsDisposed || lastVerifiedBinding != frame.Binding || lastVerifiedRevision != frame.Revision) return;
            bindingStatus.Text = known ? "Profile recognized. Save your game to keep the link."
                : "The save and mod database have different links or revisions.";
        }
        catch (Exception error) { if (!IsDisposed) bindingStatus.Text = "Mod database error. " + error.Message; }
    }

    protected override void OnFormClosed(FormClosedEventArgs args)
    {
        heartbeat.Stop();
        StopFunBridge();
        view.Write(0, 0u);
        view.Write(4, 0);
        exchange.Dispose();
        CancelQueuedCommands();
        heartbeat.Dispose();
        view.Dispose();
        mapping.Dispose();
        base.OnFormClosed(args);
    }
}

internal static class ToolkitTheme
{
    internal static readonly Color Window = Color.FromArgb(13, 17, 24);
    internal static readonly Color Card = Color.FromArgb(22, 28, 38);
    internal static readonly Color Border = Color.FromArgb(49, 59, 73);
    internal static readonly Color Hover = Color.FromArgb(31, 40, 53);
    internal static readonly Color Button = Color.FromArgb(34, 43, 56);
    internal static readonly Color Text = Color.FromArgb(239, 242, 247);
    internal static readonly Color Muted = Color.FromArgb(166, 178, 194);
    internal static readonly Color Accent = Color.FromArgb(101, 225, 194);
    internal static readonly Color Warning = Color.FromArgb(241, 192, 119);
    internal static readonly Color Error = Color.FromArgb(247, 132, 140);

    internal static Font Font(float size, bool bold)
    {
        return new Font("Segoe UI", size, bold ? FontStyle.Bold : FontStyle.Regular);
    }

    internal static Label Label(string text, float size, bool bold, Color color)
    {
        return new Label { Text = text, AutoSize = false, Font = Font(size, bold), ForeColor = color,
            BackColor = Color.Transparent, TextAlign = ContentAlignment.MiddleLeft, UseMnemonic = false };
    }

    internal static void StyleButton(Button button, bool primary)
    {
        var toolkitButton = button as ToolkitButton;
        if (toolkitButton != null) toolkitButton.Primary = primary;
        button.FlatStyle = FlatStyle.Flat;
        button.FlatAppearance.BorderSize = 1;
        button.FlatAppearance.BorderColor = primary ? Color.FromArgb(76, 158, 142) : Border;
        button.FlatAppearance.MouseOverBackColor = primary ? Color.FromArgb(36, 82, 77) : Hover;
        button.FlatAppearance.MouseDownBackColor = primary ? Color.FromArgb(29, 68, 64) : Window;
        button.BackColor = primary ? Color.FromArgb(29, 59, 57) : Button;
        button.ForeColor = primary ? Accent : Text;
        button.Font = Font(10f, true);
        button.UseVisualStyleBackColor = false;
        button.Cursor = Cursors.Hand;
        button.TextAlign = ContentAlignment.MiddleCenter;
    }

    internal static Color Mix(Color foreground, Color background, float alpha)
    {
        return Color.FromArgb((int)(background.R + (foreground.R - background.R) * alpha),
            (int)(background.G + (foreground.G - background.G) * alpha),
            (int)(background.B + (foreground.B - background.B) * alpha));
    }

    internal static GraphicsPath Rounded(RectangleF rectangle, float radius)
    {
        float diameter = Math.Min(radius * 2, Math.Min(rectangle.Width, rectangle.Height));
        var path = new GraphicsPath();
        path.AddArc(rectangle.X, rectangle.Y, diameter, diameter, 180, 90);
        path.AddArc(rectangle.Right - diameter, rectangle.Y, diameter, diameter, 270, 90);
        path.AddArc(rectangle.Right - diameter, rectangle.Bottom - diameter, diameter, diameter, 0, 90);
        path.AddArc(rectangle.X, rectangle.Bottom - diameter, diameter, diameter, 90, 90);
        path.CloseFigure();
        return path;
    }
}

internal sealed class ToolkitButton : Button
{
    internal bool Primary { get; set; }
    private bool hovered, pressed;

    internal ToolkitButton()
    {
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
    }

    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = pressed = false; Invalidate(); }
    protected override void OnMouseDown(MouseEventArgs e) { base.OnMouseDown(e); pressed = true; Invalidate(); }
    protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); pressed = false; Invalidate(); }
    protected override void OnEnabledChanged(EventArgs e) { base.OnEnabledChanged(e); Invalidate(); }
    protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
    protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.Clear(ToolkitTheme.Card);
        if (Width <= 2 || Height <= 2) return;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        Color surface = !Enabled ? ToolkitTheme.Mix(ToolkitTheme.Border, ToolkitTheme.Card, .23f) :
            pressed ? FlatAppearance.MouseDownBackColor : hovered ? FlatAppearance.MouseOverBackColor : BackColor;
        Color outline = !Enabled ? ToolkitTheme.Border : FlatAppearance.BorderColor;
        Color caption = !Enabled ? ToolkitTheme.Muted : Primary ? ToolkitTheme.Accent : ToolkitTheme.Text;
        using (var shape = ToolkitTheme.Rounded(new RectangleF(.5f, .5f, Width - 1f, Height - 1f), 7f))
        using (var fill = new SolidBrush(surface))
        using (var border = new Pen(outline))
        {
            g.FillPath(fill, shape);
            g.DrawPath(border, shape);
            if (Enabled && Focused && ShowFocusCues)
            {
                using (var focus = new Pen(ToolkitTheme.Accent) { DashStyle = DashStyle.Dot })
                    g.DrawPath(focus, shape);
            }
        }
        TextRenderer.DrawText(g, Text, Font, ClientRectangle, caption, TextFormatFlags.HorizontalCenter |
            TextFormatFlags.VerticalCenter | TextFormatFlags.SingleLine | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
    }
}

internal sealed class ToolkitCard : Panel
{
    internal ToolkitCard()
    {
        BackColor = ToolkitTheme.Card;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
        ResizeRedraw = true;
    }

    protected override void OnPaintBackground(PaintEventArgs e)
    {
        e.Graphics.Clear(ToolkitTheme.Window);
        if (Width <= 2 || Height <= 2) return;
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;
        using (var shape = ToolkitTheme.Rounded(new RectangleF(.5f, .5f, Width - 1f, Height - 1f), 12f))
        using (var surface = new SolidBrush(ToolkitTheme.Card))
        using (var border = new Pen(ToolkitTheme.Border))
        {
            e.Graphics.FillPath(surface, shape);
            e.Graphics.DrawPath(border, shape);
        }
    }
}

internal sealed class FeatureToggle : CheckBox
{
    private readonly string detail;
    private readonly Font headingFont = ToolkitTheme.Font(10.5f, true);
    private readonly Font detailFont = ToolkitTheme.Font(9f, false);
    private bool hovered;

    internal FeatureToggle(string title, string description)
    {
        Text = title;
        detail = description;
        AccessibleDescription = description;
        AutoSize = false;
        BackColor = ToolkitTheme.Card;
        ForeColor = ToolkitTheme.Text;
        Cursor = Cursors.Hand;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
    }

    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); hovered = true; Invalidate(); }
    protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); hovered = false; Invalidate(); }
    protected override void OnCheckedChanged(EventArgs e) { base.OnCheckedChanged(e); Invalidate(); }
    protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }
    protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        g.Clear(ToolkitTheme.Card);
        if (Width < 60 || Height < 24) return;
        g.SmoothingMode = SmoothingMode.AntiAlias;
        if (hovered || Focused)
        {
            using (var background = ToolkitTheme.Rounded(new RectangleF(0, 0, Width - 1, Height - 1), 7))
            using (var fill = new SolidBrush(ToolkitTheme.Hover)) g.FillPath(fill, background);
        }
        var captionFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis |
            TextFormatFlags.NoPadding | TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix;
        int textWidth = Width - 63;
        TextRenderer.DrawText(g, Text, headingFont, new Rectangle(8, 5, textWidth, 23),
            ToolkitTheme.Text, captionFlags);
        TextRenderer.DrawText(g, detail, detailFont, new Rectangle(8, 29, textWidth, 18),
            ToolkitTheme.Muted, captionFlags);

        var track = new RectangleF(Width - 49, (Height - 24) / 2f, 42, 24);
        using (var shape = ToolkitTheme.Rounded(track, 12))
        using (var fill = new SolidBrush(Checked ? ToolkitTheme.Accent : ToolkitTheme.Border))
        using (var handle = new SolidBrush(Checked ? ToolkitTheme.Window : ToolkitTheme.Muted))
        {
            g.FillPath(fill, shape);
            const float dot = 16f;
            float thumb = Checked ? track.Right - dot - 4f : track.X + 4f;
            g.FillEllipse(handle, thumb, track.Y + 4f, dot, dot);
            if (Focused && ShowFocusCues)
            {
                using (var focus = new Pen(ToolkitTheme.Accent) { DashStyle = DashStyle.Dot })
                    g.DrawPath(focus, shape);
            }
        }
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) { headingFont.Dispose(); detailFont.Dispose(); }
        base.Dispose(disposing);
    }
}
