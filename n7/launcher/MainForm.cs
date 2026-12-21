// Windows Forms, .NET Framework 4.8, x64, C# 5.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.IO;
using System.Threading.Tasks;
using System.Windows.Forms;

internal sealed class MainForm : Form
{
    static readonly Color Ink = Color.FromArgb(11, 30, 34);
    static readonly Color Surface = Color.FromArgb(17, 47, 51);
    static readonly Color Deep = Color.FromArgb(8, 24, 28);
    static readonly Color Rule = Color.FromArgb(46, 81, 83);
    static readonly Color Gold = Color.FromArgb(237, 199, 129);
    static readonly Color Cream = Color.FromArgb(246, 243, 230);
    static readonly Color Soft = Color.FromArgb(173, 201, 199);
    static readonly Color Warning = Color.FromArgb(255, 170, 143);
    const int WidthUnits = 768;

    readonly int dpi;
    readonly List<Font> fonts = new List<Font>();
    readonly Panel page, sources, installedInfo, options, profiles, footer, progressTrack, progressBar;
    readonly TextBox recomp, data;
    readonly Label state, profile, location, message;
    readonly Switch fast, coop, mortality;
    readonly Rate fps30, fps60;
    readonly Command prepare, play, saves;
    readonly ToolTip help = new ToolTip();
    bool installed, busy;
    int request;

    static int SystemDpi()
    {
        using (Graphics g = Graphics.FromHwnd(IntPtr.Zero)) return (int)Math.Round(g.DpiX);
    }

    int U(int n) { return (n * dpi + 48) / 96; }
    Font Face(int size, bool bold, string family = "Segoe UI")
    {
        Font f = new Font(family, U(size), bold ? FontStyle.Bold : FontStyle.Regular, GraphicsUnit.Pixel);
        fonts.Add(f);
        return f;
    }
    T Place<T>(Control parent, T item, int x, int y, int w, int h) where T : Control
    {
        item.SetBounds(U(x), U(y), U(x + w) - U(x), U(y + h) - U(y));
        parent.Controls.Add(item);
        return item;
    }
    Panel Area(Control parent, int x, int y, int w, int h, Color fill)
    {
        return Place(parent, new Panel { BackColor = fill }, x, y, w, h);
    }
    Label Caption(Control parent, string text, Font font, Color ink, int x, int y, int w, int h)
    {
        return Place(parent, new Label { Text = text, AutoSize = false, AutoEllipsis = true,
            UseMnemonic = false, ForeColor = ink, Font = font, BackColor = Color.Transparent,
            TextAlign = ContentAlignment.MiddleLeft }, x, y, w, h);
    }

    sealed class Command : Button
    {
        public bool Primary;
        bool over, down;
        public Command() { FlatStyle = FlatStyle.Flat; FlatAppearance.BorderSize = 0; Cursor = Cursors.Hand; }
        protected override void OnMouseEnter(EventArgs e) { over = true; base.OnMouseEnter(e); Invalidate(); }
        protected override void OnMouseLeave(EventArgs e) { over = down = false; base.OnMouseLeave(e); Invalidate(); }
        protected override void OnMouseDown(MouseEventArgs e) { down = true; base.OnMouseDown(e); Invalidate(); }
        protected override void OnMouseUp(MouseEventArgs e) { down = false; base.OnMouseUp(e); Invalidate(); }
        protected override void OnPaint(PaintEventArgs e)
        {
            Color bg = Primary ? Gold : Surface;
            if (Enabled && over) bg = down ? ControlPaint.Dark(bg, .08f) : ControlPaint.Light(bg, .17f);
            if (!Enabled) bg = Rule;
            e.Graphics.Clear(bg);
            ControlPaint.DrawBorder(e.Graphics, ClientRectangle,
                Enabled && (Focused || over) ? Cream : Primary && Enabled ? Gold : Rule, ButtonBorderStyle.Solid);
            TextRenderer.DrawText(e.Graphics, Text, Font, ClientRectangle, !Enabled ? Soft : Primary ? Deep : Cream,
                TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPrefix);
            if (Focused && ShowFocusCues)
                ControlPaint.DrawFocusRectangle(e.Graphics, Rectangle.Inflate(ClientRectangle, -4, -4), Deep, bg);
        }
    }

    Command ButtonAt(Control parent, string text, int x, int y, int w, int h, EventHandler click, bool primary)
    {
        Command c = Place(parent, new Command { Text = text, Primary = primary, Font = Face(primary ? 16 : 14, true) },
                          x, y, w, h);
        c.Click += click;
        return c;
    }

    sealed class Rate : RadioButton
    {
        protected override void OnPaint(PaintEventArgs e)
        {
            Color fill = Checked ? Color.FromArgb(43, 73, 71) : Deep;
            e.Graphics.Clear(fill);
            ControlPaint.DrawBorder(e.Graphics, ClientRectangle, Checked ? Gold : Rule, ButtonBorderStyle.Solid);
            TextRenderer.DrawText(e.Graphics, Text, Font, ClientRectangle, Enabled && Checked ? Gold : Soft,
                                  TextFormatFlags.VerticalCenter | TextFormatFlags.HorizontalCenter);
            if (Focused && ShowFocusCues)
                ControlPaint.DrawFocusRectangle(e.Graphics, Rectangle.Inflate(ClientRectangle, -4, -4), Cream, fill);
        }
    }

    sealed class Switch : CheckBox
    {
        public MainForm Host;
        public Font DetailFont;
        public string Detail;
        public bool Experimental;
        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics;
            g.Clear(Surface);
            int k = Host.U(10), left = Host.U(52), top = Height / 2 - k;
            Color track = Enabled && Checked ? Gold : Rule;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using (SolidBrush brush = new SolidBrush(track))
            {
                g.FillEllipse(brush, 0, top, k * 2, k * 2);
                g.FillEllipse(brush, k * 2, top, k * 2, k * 2);
                g.FillRectangle(brush, k, top, k * 2, k * 2);
            }
            int pad = Host.U(3);
            using (SolidBrush brush = new SolidBrush(Checked ? Deep : Soft))
                g.FillEllipse(brush, (Checked ? k * 2 : 0) + pad, top + pad, 2 * (k - pad), 2 * (k - pad));
            const TextFormatFlags flags = TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix |
                TextFormatFlags.SingleLine | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis;
            TextRenderer.DrawText(g, Text, Font, new Rectangle(left, Host.U(8), Width-left, Host.U(22)),
                                  Enabled ? Cream : Soft, flags);
            TextRenderer.DrawText(g, Detail, DetailFont, new Rectangle(left, Host.U(30), Width-left, Host.U(21)),
                                  Soft, flags);
            if (Experimental)
            {
                int x = left + TextRenderer.MeasureText(g, Text, Font, Size.Empty,
                            TextFormatFlags.NoPadding | TextFormatFlags.SingleLine).Width + Host.U(12);
                TextRenderer.DrawText(g, "Experimental", DetailFont, new Rectangle(x, Host.U(9), Host.U(120), Host.U(22)),
                                      Gold, flags);
            }
            if (Focused && ShowFocusCues)
                ControlPaint.DrawFocusRectangle(g, Rectangle.Inflate(ClientRectangle, -2, -2), Cream, Surface);
        }
    }

    Switch Option(string title, string detail, int y, int width, bool experimental)
    {
        return Place(options, new Switch { Host = this, Text = title, Detail = detail, Font = Face(15, true),
            DetailFont = Face(13, false), Cursor = Cursors.Hand, AutoSize = false, Experimental = experimental,
            AccessibleName = experimental ? title + " (experimental)" : title, AccessibleDescription = detail },
            18, y, width, 59);
    }

    TextBox Folder(string title, int y, string description)
    {
        Caption(sources, title, Face(14, true), Cream, 0, y, 142, 34);
        Panel line = Area(sources, 150, y, 462, 34, Rule);
        Panel inner = Area(line, 1, 1, 460, 32, Deep);
        TextBox box = Place(inner, new TextBox { BorderStyle = BorderStyle.None, BackColor = Deep,
            ForeColor = Cream, Font = Face(14, false), AccessibleName = title, AccessibleDescription = description,
            AutoSize = false, MaxLength = 32767 }, 8, 6, 443, 23);
        box.Enter += delegate { line.BackColor = Gold; };
        box.Leave += delegate { line.BackColor = Rule; };
        ButtonAt(sources, "Browse...", 622, y, 98, 34, delegate {
            using (FolderBrowserDialog picker = new FolderBrowserDialog())
            {
                picker.Description = description;
                picker.ShowNewFolderButton = false;
                string start = box.Text.Trim();
                if (start.Length == 0) start = recomp.Text.Trim();
                if (Directory.Exists(start)) picker.SelectedPath = start;
                if (picker.ShowDialog(this) == DialogResult.OK) box.Text = picker.SelectedPath;
            }
        }, false).AccessibleName = "Browse for " + title;
        return box;
    }

    public MainForm() : this(SystemDpi()) { }
    internal MainForm(int scaleDpi)
    {
        dpi = scaleDpi;
        AutoScaleMode = AutoScaleMode.None;
        Text = "Fable II  |  N7 Performance Mod";
        FormBorderStyle = FormBorderStyle.FixedSingle;
        StartPosition = FormStartPosition.CenterScreen;
        MaximizeBox = false;
        ShowIcon = false;
        BackColor = Ink;
        DoubleBuffered = true;
        AutoScroll = true;
        SuspendLayout();
        page = Area(this, 0, 0, WidthUnits, 560, Ink);
        Panel head = Area(page, 0, 0, WidthUnits, 74, Surface);
        head.Paint += delegate(object sender, PaintEventArgs e) {
            using (LinearGradientBrush brush = new LinearGradientBrush(head.ClientRectangle,
                   Color.FromArgb(26, 66, 66), Surface, 0f))
                e.Graphics.FillRectangle(brush, head.ClientRectangle);
        };
        Caption(head, "Fable II", Face(32, true, "Georgia"), Cream, 22, 10, 149, 50);
        Area(head, 173, 18, 1, 37, Rule);
        Caption(head, "N7  /  PERFORMANCE MOD", Face(14, true), Gold, 192, 13, 332, 24);
        Caption(head, "Recomp 1.7.0    \u00b7    Game of the Year Edition", Face(13, false), Soft, 192, 36, 380, 22);
        state = Caption(head, "", Face(14, true), Gold, 570, 20, 174, 30);
        state.TextAlign = ContentAlignment.MiddleRight;
        Area(head, 0, 73, WidthUnits, 1, Rule);
        sources = Area(page, 24, 86, 720, 125, Ink);
        Caption(sources, "Game folders", Face(17, true), Cream, 0, 0, 175, 24);
        Label setup = Caption(sources, "First setup needs about 7 GB. Your original files stay unchanged.",
                              Face(13, false), Soft, 181, 0, 539, 24);
        setup.TextAlign = ContentAlignment.MiddleRight;
        recomp = Folder("Recomp 1.7.0", 29, "Choose the folder containing Fable II Recomp 1.7.0.");
        data = Folder("Extracted GOTY", 71, "Choose the folder containing the extracted GOTY game files.");
        Caption(sources, "Leave blank if the extracted content is in the Recomp folder.",
                Face(13, false), Soft, 150, 105, 570, 20);
        installedInfo = Area(page, 24, 84, 720, 35, Ink);
        Caption(installedInfo, "Mod folder", Face(14, true), Cream, 0, 0, 106, 34);
        location = Caption(installedInfo, "", Face(13, false), Soft, 107, 0, 613, 34);
        options = Area(page, 24, 220, 720, 180, Surface);
        fast = Option("Reduced GPU synchronization", "Turn this off if you see visual glitches.", 0, 429, false);
        fast.Checked = true;
        Caption(options, "Frame rate", Face(13, false), Soft, 456, 13, 84, 34);
        fps30 = Place(options, new Rate { Text = "30 FPS", AutoSize = false, Font = Face(13, true),
                       Cursor = Cursors.Hand }, 540, 13, 82, 34);
        fps60 = Place(options, new Rate { Text = "60 FPS", AutoSize = false, Font = Face(13, true),
                       Cursor = Cursors.Hand, Checked = true }, 622, 13, 80, 34);
        Area(options, 18, 59, 684, 1, Rule);
        coop = Option("Local co-op", "Use End for controls, F6 to join as Player 2 and P for photo mode.", 60, 684, false);
        Area(options, 18, 119, 684, 1, Rule);
        mortality = Option("Villager child mortality", "Known quest NPCs are excluded. This uses a separate save profile.",
                           120, 684, true);
        profiles = Area(page, 24, 405, 720, 63, Ink);
        profile = Caption(profiles, "", Face(14, true), Cream, 0, 5, 550, 24);
        Caption(profiles, "Saves stay separate. Existing saves are never imported automatically.",
                Face(13, false), Soft, 0, 27, 570, 24);
        saves = ButtonAt(profiles, "Open saves", 588, 12, 132, 34, OpenSaves, false);
        mortality.CheckedChanged += delegate { SetProfile(); };
        SetProfile();
        footer = Area(page, 0, 469, WidthUnits, 85, Deep);
        Area(footer, 0, 0, WidthUnits, 1, Rule);
        message = Caption(footer, "", Face(13, false), Soft, 23, 7, 402, 60);
        progressTrack = Area(footer, 27, 67, 392, 3, Rule);
        progressBar = Area(progressTrack, 0, 0, 0, 3, Gold);
        prepare = ButtonAt(footer, "Prepare only", 444, 18, 154, 46, delegate { Start(false); }, false);
        play = ButtonAt(footer, "Play", 610, 18, 134, 46, delegate { Start(true); }, true);
        help.SetToolTip(prepare, "Set up the mod and save these settings without starting the game.");
        help.SetToolTip(play, "Prepare the mod if needed, then launch the game.");
        try
        {
            SetupView(Mod.Installed);
            if (!installed) recomp.Text = Mod.Guess() ?? "";
            else {
                string path = Path.Combine(Mod.Local,"options.txt");
                if (File.Exists(path)) {
                    string flags = File.ReadAllText(path).Trim();
                    if (System.Text.RegularExpressions.Regex.IsMatch(flags, @"^[01]{4}$")) {
                        fast.Checked = flags[0] == '1';
                        fps30.Checked = flags[1] == '1';
                        fps60.Checked = !fps30.Checked;
                        coop.Checked = flags[2] == '1';
                        mortality.Checked = flags[3] == '1';
                        SetProfile();
                    }
                }
            }
            Notice(installed ? "Ready to play. Prepare only updates the settings." :
                   "Prepare only sets up the mod without starting the game.", false, -1);
        }
        catch (Exception ex) { SetupView(false); Notice(ex.Message, true, -1); }
        ResumeLayout(false);
    }

    void SetupView(bool ready)
    {
        installed = ready;
        saves.Enabled = ready && !busy;
        sources.Visible = sources.Enabled = !ready;
        installedInfo.Visible = ready;
        if (ready)
        {
            location.Text = Mod.Local;
            help.SetToolTip(location, location.Text);
        }
        int y = ready ? 128 : 220;
        options.Top = U(y);
        profiles.Top = U(y + 185);
        footer.Top = U(y + 249);
        page.Height = footer.Bottom;
        ClientSize = page.Size;
        if (Visible) FitScreen();
        state.Text = ready ? "Ready to play" : "Setup required";
    }

    protected override void OnLoad(EventArgs e)
    {
        base.OnLoad(e);
        FitScreen();
    }
    void FitScreen()
    {
        Rectangle area = Screen.FromControl(this).WorkingArea;
        int available = area.Height - (Height - ClientSize.Height) - U(12);
        if (page.Height > available)
        {
            ClientSize = new Size(page.Width + SystemInformation.VerticalScrollBarWidth, Math.Max(U(180), available));
            Top = area.Top + Math.Max(0, (area.Height - Height) / 2);
        }
    }

    void SetProfile()
    {
        profile.Text = mortality.Checked ? "Mortality profile" : "Standard profile";
    }

    void OpenSaves(object sender, EventArgs e)
    {
        if (!installed || !Mod.Installed) return;
        try
        {
            string path = Mod.Saves(mortality.Checked);
            Directory.CreateDirectory(path);
            Process.Start(new ProcessStartInfo { FileName = path, UseShellExecute = true, Verb = "open" });
        }
        catch (Exception ex) { Notice(ex.Message, true, -1); }
    }

    void Notice(string text, bool error, int percent)
    {
        progressTrack.Visible = percent >= 0;
        int amount = Math.Max(0, Math.Min(100, percent));
        progressBar.Width = progressTrack.Width * amount / 100;
        message.Text = percent < 0 ? text : amount + "%    " + text;
        help.SetToolTip(message, message.Text);
        message.ForeColor = error ? Warning : Soft;
    }

    void LockControls(bool locked)
    {
        busy = locked;
        options.Enabled = prepare.Enabled = play.Enabled = !locked;
        saves.Enabled = installed && !locked;
        sources.Enabled = !locked && !installed;
        UseWaitCursor = locked;
    }

    async void Start(bool launch)
    {
        if (busy) return;
        string folder = installed ? "" : recomp.Text.Trim().Trim('"');
        string content = installed ? "" : data.Text.Trim().Trim('"');
        if (!installed && folder.Length == 0)
        {
            Notice("Choose the Recomp 1.7.0 folder first.", true, -1);
            recomp.Focus();
            return;
        }
        bool together = coop.Checked, experimental = mortality.Checked, reduced = fast.Checked;
        int fps = fps60.Checked ? 60 : 30;
        int id = ++request;
        LockControls(true);
        state.Text = launch ? "Starting game" : "Preparing";
        Notice("Checking the game files...", false, 0);
        bool success = false;
        try
        {
            Action<string, int> update = delegate(string text, int value)
            {
                BeginInvoke((Action)delegate
                {
                    if (busy && id == request) Notice(text, false, value);
                });
            };
            await Task.Run(delegate
            {
                Mod.Run(folder, content, together, experimental, reduced, fps, launch, update);
            });
            success = true;
            if (!launch)
            {
                SetupView(Mod.Installed);
                Notice("Setup complete. Select Play to start the game.", false, -1);
            }
        }
        catch (Exception ex)
        {
            state.Text = "Action needed";
            Notice(ex.Message, true, -1);
        }
        finally { LockControls(false); }
        if (success && launch) Close();
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        base.OnFormClosing(e);
        if (busy && e.CloseReason == CloseReason.UserClosing) e.Cancel = true;
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) help.Dispose();
        base.Dispose(disposing);
        if (disposing)
        {
            foreach (Font font in fonts) font.Dispose();
            fonts.Clear();
        }
    }
}
