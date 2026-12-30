// Pristern IDLE: نافذة Shell ومحرر، على غرار Python IDLE
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

static class Program
{
    [STAThread]
    static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        Theme.Load();
        Shell shell = new Shell();
        if (args.Length > 0 && File.Exists(args[0]))
            shell.Shown += delegate { new Editor(shell, Path.GetFullPath(args[0])).Show(); };
        Application.Run(shell);
    }

    public static ToolStripMenuItem Item(string text, Keys keys, EventHandler action)
    {
        ToolStripMenuItem item = new ToolStripMenuItem(text, null, action);
        item.ShortcutKeys = keys;
        return item;
    }

    public static RichTextBox Box()
    {
        RichTextBox box = new RichTextBox();
        box.Dock = DockStyle.Fill;
        box.Font = new Font("Consolas", 12);
        box.BorderStyle = BorderStyle.None;
        box.WordWrap = false;
        box.DetectUrls = false;
        box.AcceptsTab = true;
        return box;
    }
}

// ---------- الخط والمظهر، وتحفظ بين مرات التشغيل ----------
static class Theme
{
    public static Font Font = new Font("Consolas", 12);
    public static bool Dark;

    static string SettingsFile()
    {
        string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Pristern");
        Directory.CreateDirectory(folder);
        return Path.Combine(folder, "idle.txt");
    }

    public static void Load()
    {
        try
        {
            string[] lines = File.ReadAllLines(SettingsFile());
            Font = new Font(lines[0], float.Parse(lines[1], CultureInfo.InvariantCulture));
            Dark = lines[2] == "dark";
        }
        catch (Exception) { }   // أول تشغيل
    }

    static void Save()
    {
        try
        {
            File.WriteAllLines(SettingsFile(), new string[] {
                Font.Name, Font.Size.ToString(CultureInfo.InvariantCulture), Dark ? "dark" : "light" });
        }
        catch (IOException) { }
    }

    public static void Changed()
    {
        Save();
        foreach (Form form in Application.OpenForms)
        {
            IThemed window = form as IThemed;
            if (window != null) window.ApplyTheme();
        }
    }

    public static Color Back { get { return Dark ? Color.FromArgb(30, 30, 30) : Color.White; } }
    public static Color Fore { get { return Dark ? Color.Gainsboro : Color.Black; } }

    public static void Resize(float step)
    {
        float size = Math.Max(8, Math.Min(40, Font.Size + step));
        Font = new Font(Font.Name, size);
        Changed();
    }

    public static ToolStripMenuItem OptionsMenu()
    {
        ToolStripMenuItem menu = new ToolStripMenuItem("Options");
        menu.DropDownItems.Add(Program.Item("Font...", Keys.None, delegate
        {
            using (FontDialog dialog = new FontDialog())
            {
                dialog.Font = Font;
                dialog.ShowEffects = false;
                if (dialog.ShowDialog() == DialogResult.OK) { Font = dialog.Font; Changed(); }
            }
        }));
        menu.DropDownItems.Add(Program.Item("Bigger Text", Keys.Control | Keys.Oemplus, delegate { Resize(1); }));
        menu.DropDownItems.Add(Program.Item("Smaller Text", Keys.Control | Keys.OemMinus, delegate { Resize(-1); }));
        menu.DropDownItems.Add(Program.Item("Light / Dark Theme", Keys.None, delegate { Dark = !Dark; Changed(); }));
        return menu;
    }

    public static ToolStripMenuItem HelpMenu()
    {
        ToolStripMenuItem menu = new ToolStripMenuItem("Help");
        menu.DropDownItems.Add(Program.Item("Pristern Reference", Keys.F1, delegate
        {
            MessageBox.Show(
                "let x = 5        ptprint(\"x\", x)        input(\"name: \")\n" +
                "if (x > 1):      elif (x == 1):          else:\n" +
                "while (x > 0):   for (let i = 0, i < 5, i++):   for item in list:\n" +
                "def f(a, b=1):   class Dog(Animal):      super().init(name)\n" +
                "try:             except as e:            f\"total {x}\"\n\n" +
                "Libraries (import name):\n" +
                "math  lists  text  random  num  numpy  pandas  csv  json\n" +
                "tkinter  pyqt  kivy  game  turtle  matplotlib  sound  android\n" +
                "time  database  opencv (PNG JPG BMP)  requests  install",
                "Pristern Reference");
        }));
        return menu;
    }
}

interface IThemed { void ApplyTheme(); }

// ---------- نافذة Shell ----------
// أيقونة البرنامج المضمنة في ملف exe
static class AppIcon
{
    public static readonly System.Drawing.Icon Value =
        System.Drawing.Icon.ExtractAssociatedIcon(Application.ExecutablePath);
}

class Shell : Form, IThemed
{
    readonly RichTextBox box = Program.Box();
    readonly StringBuilder pending = new StringBuilder();
    readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
    readonly List<string> history = new List<string>();
    Process process;
    GuiHost gui;
    StringBuilder command;           // أمر رسم لم يكتمل سطره بعد
    int inputStart, historyAt;
    bool painting;                   // يمنع إعادة التلوين أثناء التلوين
    string interpreter;

    public Shell()
    {
        Icon = AppIcon.Value;
        Text = "Pristern IDLE - Shell";
        Size = new Size(820, 560);
        StartPosition = FormStartPosition.CenterScreen;

        MenuStrip menu = new MenuStrip();
        ToolStripMenuItem file = new ToolStripMenuItem("File");
        file.DropDownItems.Add(Program.Item("New File", Keys.Control | Keys.N, delegate { new Editor(this, null).Show(); }));
        file.DropDownItems.Add(Program.Item("Open...", Keys.Control | Keys.O, delegate { OpenFile(); }));
        file.DropDownItems.Add(Program.Item("Exit", Keys.Control | Keys.Q, delegate { Close(); }));
        ToolStripMenuItem shellMenu = new ToolStripMenuItem("Shell");
        shellMenu.DropDownItems.Add(Program.Item("Restart Shell (stop program)", Keys.Control | Keys.F6, delegate { Restart(null); }));
        ToolStripMenuItem edit = new ToolStripMenuItem("Edit");
        edit.DropDownItems.Add(Program.Item("Copy", Keys.None, delegate { box.Copy(); }));
        edit.DropDownItems.Add(Program.Item("Paste", Keys.None, delegate { Paste(); }));
        edit.DropDownItems.Add(Program.Item("Select All", Keys.Control | Keys.A, delegate { box.SelectAll(); }));
        edit.DropDownItems.Add(Program.Item("Clear Shell", Keys.Control | Keys.L, delegate { box.Clear(); inputStart = 0; Send(""); }));
        menu.Items.Add(file);
        menu.Items.Add(edit);
        menu.Items.Add(shellMenu);
        menu.Items.Add(Theme.OptionsMenu());
        menu.Items.Add(Theme.HelpMenu());
        ContextMenuStrip popup = new ContextMenuStrip();
        popup.Items.Add("Copy", null, delegate { box.Copy(); });
        popup.Items.Add("Paste", null, delegate { Paste(); });
        popup.Items.Add("Select All", null, delegate { box.SelectAll(); });
        box.ContextMenuStrip = popup;
        Controls.Add(box);
        Controls.Add(menu);
        MainMenuStrip = menu;

        box.KeyDown += OnKeyDown;
        box.KeyPress += delegate { KeepCaretInInput(); };
        box.TextChanged += delegate { PaintInput(); };
        timer.Interval = 50;
        timer.Tick += delegate { Flush(); };
        timer.Start();
        Shown += delegate { box.Focus(); Restart(null); };
        ApplyTheme();
        // لا نغلق قبل أن تسأل المحررات عن حفظ التعديلات
        FormClosing += delegate(object sender, FormClosingEventArgs e)
        {
            List<Editor> editors = new List<Editor>();
            foreach (Form form in Application.OpenForms)
                if (form is Editor) editors.Add((Editor)form);
            foreach (Editor editor in editors)
            {
                editor.Close();
                if (!editor.IsDisposed) { e.Cancel = true; return; }
            }
        };
        FormClosed += delegate { Kill(); };
    }

    public void OpenFile()
    {
        using (OpenFileDialog dialog = new OpenFileDialog())
        {
            dialog.Filter = "Pristern (*.ptn)|*.ptn|All files (*.*)|*.*";
            if (dialog.ShowDialog() == DialogResult.OK) new Editor(this, dialog.FileName).Show();
        }
    }

    // يستخرج المفسر المضمّن داخل البرنامج
    string Interpreter()
    {
        if (interpreter != null) return interpreter;
        string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Pristern");
        Directory.CreateDirectory(folder);
        string path = Path.Combine(folder, "pristern.exe");
        try
        {
            using (Stream source = Assembly.GetExecutingAssembly().GetManifestResourceStream("pristern.exe"))
            using (FileStream target = File.Create(path))
                source.CopyTo(target);
        }
        catch (IOException)
        {
            if (!File.Exists(path)) throw;   // قيد الاستخدام من نافذة أخرى
        }
        return interpreter = path;
    }

    void Kill()
    {
        Process old = process;
        process = null;
        command = null;
        if (gui != null) gui.Close();
        gui = new GuiHost(Send);
        if (old == null) return;
        try { old.Kill(); } catch (Exception) { }
        lock (pending) pending.Length = 0;
    }

    // يعيد تشغيل المفسر، ومع script يشغل الملف ثم يبقى تفاعليا
    public void Restart(string script)
    {
        Kill();
        if (script != null) Append("\n===== RESTART: " + script + " =====\n");
        else if (box.TextLength > 0) Append("\n===== RESTART: Shell =====\n");
        try
        {
            ProcessStartInfo info = new ProcessStartInfo(Interpreter());
            info.Arguments = script == null ? "" : "-i \"" + script + "\"";
            info.WorkingDirectory = script == null
                ? Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments)
                : Path.GetDirectoryName(script);
            info.UseShellExecute = false;
            info.CreateNoWindow = true;
            info.RedirectStandardInput = true;
            info.RedirectStandardOutput = true;
            info.EnvironmentVariables["PRISTERN_GUI"] = "1";
            info.EnvironmentVariables["PRISTERN_LIBS"] = Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), "libs");
            info.StandardOutputEncoding = Encoding.UTF8;
            Process started = Process.Start(info);
            process = started;
            Thread reader = new Thread(delegate() { Read(started); });
            reader.IsBackground = true;
            reader.Start();
        }
        catch (Exception e)
        {
            Append("Cannot start the interpreter: " + e.Message + "\n");
        }
    }

    void Read(Process source)
    {
        char[] buffer = new char[4096];
        try
        {
            int count;
            while ((count = source.StandardOutput.Read(buffer, 0, buffer.Length)) > 0)
            {
                if (source != process) return;
                bool full;
                lock (pending)
                {
                    pending.Append(buffer, 0, count);
                    full = pending.Length > 100000;
                }
                if (full) Thread.Sleep(100);   // حلقة تطبع بلا توقف
            }
        }
        catch (Exception) { }
    }

    void Flush()
    {
        string text;
        lock (pending)
        {
            if (pending.Length == 0) return;
            text = pending.ToString();
            pending.Length = 0;
        }
        // الأسطر البادئة بالرمز 0x1E أوامر للنوافذ، والباقي ناتج عادي
        StringBuilder output = new StringBuilder();
        foreach (char c in text)
        {
            if (command == null)
            {
                if (c == '\x1e') command = new StringBuilder();
                else if (c != '\r') output.Append(c);
            }
            else if (c == '\n')
            {
                gui.Run(command.ToString());
                command = null;
            }
            else if (c != '\r') command.Append(c);
        }
        if (output.Length > 0) Append(output.ToString());
    }

    // يضيف ناتج البرنامج قبل ما يكتبه المستخدم الآن
    void Paint(int at, int length, Color color)
    {
        if (length <= 0) return;
        box.Select(at, length);
        box.SelectionColor = color;
    }

    void PaintCode(int at, string code)
    {
        Paint(at, code.Length, Theme.Fore);
        foreach (Match m in Editor.tokens.Matches(code))
            Paint(at + m.Index, m.Length, Editor.TokenColor(m));
    }

    // يلون الأسطر من from إلى to: علامة الإدخال ثم الناتج أو الخطأ
    void PaintLines(int from, int to, bool typedCode)
    {
        Color output = Theme.Dark ? Color.LightSkyBlue : Color.Blue;
        Color error = Theme.Dark ? Color.Tomato : Color.Red;
        Color prompt = Theme.Dark ? Color.Orange : Color.Chocolate;
        string text = box.Text;
        to = Math.Min(to, text.Length);
        int at = from <= 0 || text.Length == 0 ? 0 : text.LastIndexOf('\n', Math.Min(from, text.Length) - 1) + 1;
        if (to - at > 20000)
        {
            Paint(at, to - at, output);
            return;
        }
        while (at < to)
        {
            int end = text.IndexOf('\n', at);
            if (end < 0 || end > to) end = to;
            string line = text.Substring(at, end - at);
            int skip = 0;
            while (line.Length >= skip + 4 &&
                   (string.CompareOrdinal(line, skip, ">>> ", 0, 4) == 0 || string.CompareOrdinal(line, skip, "... ", 0, 4) == 0))
                skip += 4;
            Paint(at, skip, prompt);
            string rest = line.Substring(skip);
            if (rest.StartsWith("خطأ", StringComparison.Ordinal) || rest.StartsWith("Error", StringComparison.Ordinal) ||
                rest.StartsWith("    > ", StringComparison.Ordinal) || rest.StartsWith("تلميح", StringComparison.Ordinal) ||
                rest.StartsWith("Hint:", StringComparison.Ordinal) || rest.StartsWith("Cannot start", StringComparison.Ordinal))
                Paint(at + skip, rest.Length, error);
            else if (rest.StartsWith("=====", StringComparison.Ordinal))
                Paint(at + skip, rest.Length, Color.Gray);
            else if (typedCode && skip > 0)
                PaintCode(at + skip, rest);
            else
                Paint(at + skip, rest.Length, output);
            at = end + 1;
        }
    }

    // تلوين ما يكتبه المستخدم الآن
    void PaintInput()
    {
        if (painting || inputStart > box.TextLength) return;
        painting = true;
        int start = box.SelectionStart, length = box.SelectionLength;
        Editor.SendMessage(box.Handle, 0x0B, IntPtr.Zero, IntPtr.Zero);   // إيقاف الرسم
        PaintCode(inputStart, box.Text.Substring(inputStart));
        box.Select(start, length);
        if (length == 0 && start == inputStart) box.SelectionColor = Theme.Fore;
        Editor.SendMessage(box.Handle, 0x0B, new IntPtr(1), IntPtr.Zero);
        box.Invalidate();
        painting = false;
    }

    void Append(string text)
    {
        painting = true;
        string typed = box.Text.Substring(Math.Min(inputStart, box.TextLength));
        if (box.TextLength > 200000) box.Text = box.Text.Substring(box.TextLength - 50000);
        box.Select(box.TextLength - Math.Min(typed.Length, box.TextLength), typed.Length);
        box.SelectedText = "";
        int from = box.TextLength;
        box.AppendText(text);
        PaintLines(from, box.TextLength, false);
        inputStart = box.TextLength;
        box.Select(box.TextLength, 0);
        box.AppendText(typed);
        PaintCode(inputStart, typed);
        box.Select(box.TextLength, 0);
        box.SelectionColor = Theme.Fore;
        box.ScrollToCaret();
        painting = false;
    }

    void KeepCaretInInput()
    {
        if (box.SelectionStart < inputStart) box.Select(box.TextLength, 0);
    }

    void Replace(string text)
    {
        box.Select(inputStart, box.TextLength - inputStart);
        box.SelectedText = text;
    }

    void OnKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Control && e.KeyCode == Keys.C && box.SelectionLength == 0)
        {
            Restart(null);
        }
        else if (e.KeyCode == Keys.Enter)
        {
            e.SuppressKeyPress = true;
            string line = box.Text.Substring(inputStart);
            box.Select(box.TextLength, 0);
            box.AppendText("\n");
            inputStart = box.TextLength;
            if (line.Length > 0) history.Add(line);
            historyAt = history.Count;
            Send(line);
        }
        else if (e.KeyCode == Keys.Up || e.KeyCode == Keys.Down)
        {
            e.SuppressKeyPress = true;
            historyAt = Math.Max(0, Math.Min(history.Count, historyAt + (e.KeyCode == Keys.Up ? -1 : 1)));
            Replace(historyAt < history.Count ? history[historyAt] : "");
        }
        else if (e.KeyCode == Keys.Home)
        {
            e.SuppressKeyPress = true;
            box.Select(inputStart, 0);
        }
        else if (e.KeyCode == Keys.Back)
        {
            if (box.SelectionStart < inputStart || (box.SelectionStart == inputStart && box.SelectionLength == 0))
                e.SuppressKeyPress = true;
        }
        else if (e.KeyCode == Keys.Delete || (e.Control && e.KeyCode == Keys.X))
        {
            if (box.SelectionStart < inputStart) e.SuppressKeyPress = true;
        }
        else if ((e.Control && e.KeyCode == Keys.V) || (e.Shift && e.KeyCode == Keys.Insert))
        {
            e.SuppressKeyPress = true;
            Paste();
        }
        else if (e.Control && (e.KeyCode == Keys.Z || e.KeyCode == Keys.E || e.KeyCode == Keys.R || e.KeyCode == Keys.J))
        {
            e.SuppressKeyPress = true;
        }
    }

    public void ApplyTheme()
    {
        box.Font = Theme.Font;
        box.BackColor = Theme.Back;
        box.ForeColor = Theme.Fore;
        painting = true;
        int at = box.SelectionStart;
        box.SelectAll();
        box.SelectionColor = Theme.Fore;
        int typedFrom = Math.Min(inputStart, box.TextLength);
        PaintLines(0, typedFrom, true);
        PaintCode(typedFrom, box.Text.Substring(typedFrom));
        box.Select(at, 0);
        painting = false;
    }

    // لصق عدة أسطر: كل سطر يرسل كأنه كتب وضغط Enter
    void Paste()
    {
        if (!Clipboard.ContainsText()) return;
        KeepCaretInInput();
        string[] lines = Clipboard.GetText().Replace("\r", "").Split('\n');
        for (int i = 0; i < lines.Length; i++)
        {
            box.SelectedText = lines[i];
            if (i == lines.Length - 1) break;
            string line = box.Text.Substring(inputStart);
            box.Select(box.TextLength, 0);
            box.AppendText("\n");
            inputStart = box.TextLength;
            Send(line);
        }
    }

    void Send(string line)
    {
        // حدث من نافذة بعد انتهاء المفسر لا يعيد تشغيله
        if (line.Length > 0 && line[0] == '\x1e' && (process == null || process.HasExited)) return;
        if (process == null || process.HasExited) { Restart(null); return; }
        byte[] bytes = new UTF8Encoding(false).GetBytes(line + "\n");
        try
        {
            process.StandardInput.BaseStream.Write(bytes, 0, bytes.Length);
            process.StandardInput.BaseStream.Flush();
        }
        catch (IOException) { Restart(null); }
    }
}

// ---------- نافذة المحرر ----------
class Editor : Form, IThemed
{
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr window, int message, IntPtr w, ref Point point);
    [DllImport("user32.dll")] internal static extern IntPtr SendMessage(IntPtr window, int message, IntPtr w, IntPtr l);

    public static readonly Regex tokens = new Regex(
        "(?<com>#[^\n]*)|(?<str>f?\"(?:\\\\.|[^\"\\\\\n])*\"?|f?'(?:\\\\.|[^'\\\\\n])*'?)|" +
        "(?<key>\\b(let|if|elif|else|while|for|break|continue|def|return|class|import|in|not|and|or|try|except|finally|raise|global|lambda|with|as|True|False|self|super)\\b)|" +
        "(?<fn>\\b(ptprint|input|len|int|float|str|bool|abs|round|min|max|sum|sqrt|readfile|writefile|readlines)\\b)");

    readonly Shell shell;
    readonly RichTextBox box = Program.Box();
    readonly ToolStripStatusLabel position = new ToolStripStatusLabel("Ln 1, Col 0");
    readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
    readonly Stack<string> undo = new Stack<string>();
    readonly Stack<string> redo = new Stack<string>();
    FindDialog finder;
    string path, last = "";
    bool dirty, busy;

    public Editor(Shell shell, string file)
    {
        Icon = AppIcon.Value;
        this.shell = shell;
        Size = new Size(760, 600);

        MenuStrip menu = new MenuStrip();
        ToolStripMenuItem fileMenu = new ToolStripMenuItem("File");
        fileMenu.DropDownItems.Add(Program.Item("New File", Keys.Control | Keys.N, delegate { new Editor(shell, null).Show(); }));
        fileMenu.DropDownItems.Add(Program.Item("Open...", Keys.Control | Keys.O, delegate { shell.OpenFile(); }));
        fileMenu.DropDownItems.Add(Program.Item("Save", Keys.Control | Keys.S, delegate { Save(false); }));
        fileMenu.DropDownItems.Add(Program.Item("Save As...", Keys.Control | Keys.Shift | Keys.S, delegate { Save(true); }));
        fileMenu.DropDownItems.Add(Program.Item("Close", Keys.Control | Keys.W, delegate { Close(); }));
        ToolStripMenuItem run = new ToolStripMenuItem("Run");
        run.DropDownItems.Add(Program.Item("Run Module", Keys.F5, delegate { RunModule(); }));
        ToolStripMenuItem edit = new ToolStripMenuItem("Edit");
        edit.DropDownItems.Add(Program.Item("Undo", Keys.Control | Keys.Z, delegate { History(undo, redo); }));
        edit.DropDownItems.Add(Program.Item("Redo", Keys.Control | Keys.Y, delegate { History(redo, undo); }));
        edit.DropDownItems.Add(new ToolStripSeparator());
        edit.DropDownItems.Add(Program.Item("Cut", Keys.Control | Keys.X, delegate { box.Cut(); }));
        edit.DropDownItems.Add(Program.Item("Copy", Keys.Control | Keys.C, delegate { box.Copy(); }));
        edit.DropDownItems.Add(Program.Item("Paste", Keys.Control | Keys.V, delegate { Paste(); }));
        edit.DropDownItems.Add(Program.Item("Select All", Keys.Control | Keys.A, delegate { box.SelectAll(); }));
        edit.DropDownItems.Add(new ToolStripSeparator());
        edit.DropDownItems.Add(Program.Item("Find / Replace...", Keys.Control | Keys.F, delegate { Find(); }));
        edit.DropDownItems.Add(Program.Item("Go to Line...", Keys.Control | Keys.G, delegate { GoToLine(); }));
        edit.DropDownItems.Add(Program.Item("Complete Word", Keys.Control | Keys.Space, delegate { Complete(); }));
        ToolStripMenuItem format = new ToolStripMenuItem("Format");
        format.DropDownItems.Add(Program.Item("Indent", Keys.Control | Keys.OemCloseBrackets, delegate { ChangeLines(line => "    " + line); }));
        format.DropDownItems.Add(Program.Item("Dedent", Keys.Control | Keys.OemOpenBrackets, delegate
        {
            ChangeLines(line => line.Substring(Math.Min(4, line.Length - line.TrimStart(' ').Length)));
        }));
        format.DropDownItems.Add(Program.Item("Comment", Keys.Alt | Keys.D3, delegate { ChangeLines(line => "# " + line); }));
        format.DropDownItems.Add(Program.Item("Uncomment", Keys.Alt | Keys.D4, delegate
        {
            ChangeLines(line => Regex.Replace(line, "^(\\s*)# ?", "$1"));
        }));
        menu.Items.Add(fileMenu);
        menu.Items.Add(edit);
        menu.Items.Add(format);
        menu.Items.Add(run);
        menu.Items.Add(Theme.OptionsMenu());
        menu.Items.Add(Theme.HelpMenu());
        ContextMenuStrip popup = new ContextMenuStrip();
        popup.Items.Add("Cut", null, delegate { box.Cut(); });
        popup.Items.Add("Copy", null, delegate { box.Copy(); });
        popup.Items.Add("Paste", null, delegate { Paste(); });
        popup.Items.Add("Select All", null, delegate { box.SelectAll(); });
        box.ContextMenuStrip = popup;
        StatusStrip status = new StatusStrip();
        status.Items.Add(position);
        Controls.Add(box);
        Controls.Add(menu);
        Controls.Add(status);
        MainMenuStrip = menu;

        if (file != null)
        {
            path = file;
            box.Text = File.ReadAllText(file, Encoding.UTF8).Replace("\r", "");
        }
        last = box.Text;
        UpdateTitle();
        Shown += delegate { ApplyTheme(); box.Focus(); };

        timer.Interval = 300;
        timer.Tick += delegate { timer.Stop(); Highlight(); };
        box.TextChanged += delegate
        {
            if (busy || box.Text == last) return;
            undo.Push(last);
            redo.Clear();
            last = box.Text;
            dirty = true;
            UpdateTitle();
            timer.Stop();
            timer.Start();
        };
        box.SelectionChanged += delegate
        {
            if (busy) return;
            int line = box.GetLineFromCharIndex(box.SelectionStart);
            position.Text = "Ln " + (line + 1) + ", Col " + (box.SelectionStart - box.GetFirstCharIndexFromLine(line));
        };
        box.KeyDown += OnKeyDown;
        FormClosing += delegate(object sender, FormClosingEventArgs e)
        {
            if (!dirty) return;
            DialogResult answer = MessageBox.Show("Save changes?", "Pristern IDLE", MessageBoxButtons.YesNoCancel);
            if (answer == DialogResult.Cancel || (answer == DialogResult.Yes && !Save(false))) e.Cancel = true;
        };
    }

    void UpdateTitle()
    {
        Text = (dirty ? "*" : "") + (path == null ? "untitled" : Path.GetFileName(path) + " - " + path);
    }

    bool Save(bool askName)
    {
        if (path == null || askName)
        {
            using (SaveFileDialog dialog = new SaveFileDialog())
            {
                dialog.Filter = "Pristern (*.ptn)|*.ptn";
                dialog.DefaultExt = "ptn";
                if (dialog.ShowDialog() != DialogResult.OK) return false;
                path = dialog.FileName;
            }
        }
        try
        {
            File.WriteAllText(path, box.Text.Replace("\n", "\r\n"), new UTF8Encoding(false));
        }
        catch (Exception e)
        {
            MessageBox.Show("Cannot save: " + e.Message);
            return false;
        }
        dirty = false;
        UpdateTitle();
        return true;
    }

    void RunModule()
    {
        if ((path == null || dirty) && !Save(false)) return;
        shell.Restart(path);
        shell.Activate();
    }

    void OnKeyDown(object sender, KeyEventArgs e)
    {
        if (e.KeyCode == Keys.Enter)
        {
            e.SuppressKeyPress = true;
            int number = box.GetLineFromCharIndex(box.SelectionStart);
            int start = box.GetFirstCharIndexFromLine(number);
            string before = box.Text.Substring(start, box.SelectionStart - start);
            string indent = before.Substring(0, before.Length - before.TrimStart(' ').Length);
            if (before.TrimEnd().EndsWith(":")) indent += "    ";
            box.SelectedText = "\n" + indent;
        }
        else if (e.KeyCode == Keys.Tab)
        {
            e.SuppressKeyPress = true;
            box.SelectedText = "    ";
        }
        else if (e.Shift && e.KeyCode == Keys.Insert)
        {
            e.SuppressKeyPress = true;
            Paste();
        }
        else if (e.Control && (e.KeyCode == Keys.E || e.KeyCode == Keys.R || e.KeyCode == Keys.L || e.KeyCode == Keys.J))
        {
            e.SuppressKeyPress = true;   // تنسيقات لا تناسب محرر الكود
        }
    }

    public void ApplyTheme()
    {
        busy = true;
        box.Font = Theme.Font;
        box.BackColor = Theme.Back;
        box.ForeColor = Theme.Fore;
        busy = false;
        Highlight();
    }

    // اللصق دائما نص عادي
    void Paste()
    {
        if (Clipboard.ContainsText())
            box.SelectedText = Clipboard.GetText().Replace("\r", "").Replace("\t", "    ");
    }

    void History(Stack<string> from, Stack<string> to)
    {
        if (from.Count == 0) return;
        to.Push(box.Text);
        int at = box.SelectionStart;
        busy = true;
        box.Text = last = from.Pop();
        busy = false;
        box.Select(Math.Min(at, box.TextLength), 0);
        dirty = true;
        UpdateTitle();
        Highlight();
    }

    // يطبق تغييرا على كل الأسطر المحددة
    void ChangeLines(Func<string, string> change)
    {
        string text = box.Text;
        int first = box.GetLineFromCharIndex(box.SelectionStart);
        int end = box.SelectionStart + Math.Max(0, box.SelectionLength - 1);
        int start = box.GetFirstCharIndexFromLine(first);
        int stop = text.IndexOf('\n', Math.Min(end, text.Length));
        if (stop < 0) stop = text.Length;
        string[] lines = text.Substring(start, stop - start).Split('\n');
        for (int i = 0; i < lines.Length; i++) lines[i] = change(lines[i]);
        string joined = string.Join("\n", lines);
        box.Select(start, stop - start);
        box.SelectedText = joined;
        box.Select(start, joined.Length);
    }

    void Find()
    {
        if (finder == null || finder.IsDisposed) finder = new FindDialog(box);
        if (!finder.Visible) finder.Show(this);
        finder.Activate();
    }

    void GoToLine()
    {
        using (Form dialog = new Form())
        {
            dialog.Text = "Go to line";
            dialog.ClientSize = new Size(220, 40);
            dialog.FormBorderStyle = FormBorderStyle.FixedToolWindow;
            dialog.StartPosition = FormStartPosition.CenterParent;
            NumericUpDown number = new NumericUpDown();
            number.Minimum = 1;
            number.Maximum = Math.Max(1, box.Lines.Length);
            number.SetBounds(10, 8, 110, 24);
            Button ok = new Button();
            ok.Text = "OK";
            ok.DialogResult = DialogResult.OK;
            ok.SetBounds(130, 7, 80, 26);
            dialog.Controls.Add(number);
            dialog.Controls.Add(ok);
            dialog.AcceptButton = ok;
            if (dialog.ShowDialog(this) != DialogResult.OK) return;
            int at = box.GetFirstCharIndexFromLine((int)number.Value - 1);
            if (at >= 0) { box.Select(at, 0); box.ScrollToCaret(); }
        }
    }

    // يقترح إكمال الكلمة من كلمات اللغة وأسماء الملف
    void Complete()
    {
        int start = box.SelectionStart;
        while (start > 0 && (char.IsLetterOrDigit(box.Text[start - 1]) || box.Text[start - 1] == '_')) start--;
        int length = box.SelectionStart - start;
        string prefix = box.Text.Substring(start, length);
        SortedDictionary<string, bool> words = new SortedDictionary<string, bool>();
        string all = "let if elif else while for break continue def return class import try except finally raise global lambda with ptprint input len range " + box.Text;
        foreach (Match m in Regex.Matches(all, "[A-Za-z_]\\w+"))
            if (m.Value.StartsWith(prefix) && m.Value != prefix) words[m.Value] = true;
        if (words.Count == 0) return;
        ContextMenuStrip list = new ContextMenuStrip();
        foreach (string word in words.Keys)
        {
            string chosen = word;
            list.Items.Add(word, null, delegate { box.Select(start, length); box.SelectedText = chosen; });
            if (list.Items.Count == 15) break;
        }
        Point caret = box.GetPositionFromCharIndex(box.SelectionStart);
        list.Show(box, new Point(caret.X, caret.Y + box.Font.Height));
    }

    public static Color TokenColor(Match m)
    {
        return m.Groups["com"].Success ? (Theme.Dark ? Color.Salmon : Color.Firebrick)
            : m.Groups["str"].Success ? (Theme.Dark ? Color.LightGreen : Color.Green)
            : m.Groups["key"].Success ? (Theme.Dark ? Color.Orange : Color.DarkOrange)
            : (Theme.Dark ? Color.Plum : Color.Purple);
    }

    // تلوين الكود دون تحريك المؤشر أو الشاشة
    void Highlight()
    {
        busy = true;
        int start = box.SelectionStart, length = box.SelectionLength;
        Point scroll = Point.Empty;
        SendMessage(box.Handle, 0x4DD, IntPtr.Zero, ref scroll);   // EM_GETSCROLLPOS
        SendMessage(box.Handle, 0x0B, IntPtr.Zero, IntPtr.Zero);   // إيقاف الرسم
        box.SelectAll();
        box.SelectionColor = Theme.Fore;
        foreach (Match m in tokens.Matches(box.Text))
        {
            box.Select(m.Index, m.Length);
            box.SelectionColor = TokenColor(m);
        }
        box.Select(start, length);
        SendMessage(box.Handle, 0x4DE, IntPtr.Zero, ref scroll);   // EM_SETSCROLLPOS
        SendMessage(box.Handle, 0x0B, new IntPtr(1), IntPtr.Zero);
        box.Invalidate();
        busy = false;
    }
}

// ---------- البحث والاستبدال ----------
class FindDialog : Form
{
    readonly RichTextBox box;
    readonly TextBox find = new TextBox();
    readonly TextBox replace = new TextBox();

    public FindDialog(RichTextBox box)
    {
        Icon = AppIcon.Value;
        this.box = box;
        Text = "Find / Replace";
        ClientSize = new Size(360, 110);
        FormBorderStyle = FormBorderStyle.FixedToolWindow;
        StartPosition = FormStartPosition.CenterParent;
        Row("Find:", find, 10);
        Row("Replace:", replace, 40);
        Add("Find Next", 10, delegate { Next(); });
        Add("Replace", 125, delegate
        {
            if (find.Text.Length > 0 && string.Equals(box.SelectedText, find.Text, StringComparison.OrdinalIgnoreCase))
                box.SelectedText = replace.Text;
            Next();
        });
        Add("Replace All", 240, delegate
        {
            if (find.Text.Length == 0) return;
            string result = Regex.Replace(box.Text, Regex.Escape(find.Text),
                delegate(Match m) { return replace.Text; }, RegexOptions.IgnoreCase);
            box.SelectAll();
            box.SelectedText = result;
        });
    }

    void Row(string name, TextBox input, int top)
    {
        Label label = new Label();
        label.Text = name;
        label.SetBounds(10, top + 3, 60, 20);
        input.SetBounds(75, top, 275, 24);
        Controls.Add(label);
        Controls.Add(input);
    }

    void Add(string name, int left, EventHandler action)
    {
        Button button = new Button();
        button.Text = name;
        button.SetBounds(left, 75, 110, 26);
        button.Click += action;
        Controls.Add(button);
    }

    void Next()
    {
        if (find.Text.Length == 0) return;
        int from = box.SelectionStart + box.SelectionLength;
        int at = box.Text.IndexOf(find.Text, from, StringComparison.OrdinalIgnoreCase);
        if (at < 0) at = box.Text.IndexOf(find.Text, StringComparison.OrdinalIgnoreCase);
        if (at < 0) { MessageBox.Show("Not found"); return; }
        box.Select(at, find.Text.Length);
        box.ScrollToCaret();
        box.Focus();
        box.FindForm().Activate();
    }
}

// ---------- النوافذ: تنفيذ أوامر المفسر وإرسال الأحداث إليه ----------
class GameScreen : Panel
{
    public readonly List<string[]> Shapes = new List<string[]>();

    public GameScreen()
    {
        DoubleBuffered = true;
        BackColor = Color.Black;
    }

    static float N(string text) { return float.Parse(text, CultureInfo.InvariantCulture); }

    static Color Parse(string name)
    {
        try
        {
            Color color = name.StartsWith("#") ? ColorTranslator.FromHtml(name) : Color.FromName(name);
            return color.A == 0 ? Color.Gray : color;
        }
        catch (Exception) { return Color.Gray; }
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        Graphics g = e.Graphics;
        g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        foreach (string[] f in Shapes)
        {
            // f: draw, id, kind, numbers..., color
            string kind = f[2];
            Color color = Parse(f[f.Length - 1]);
            using (SolidBrush brush = new SolidBrush(color))
            {
                if (kind == "fill") g.FillRectangle(brush, ClientRectangle);
                else if (kind == "rect") g.FillRectangle(brush, N(f[3]), N(f[4]), N(f[5]), N(f[6]));
                else if (kind == "circle") g.FillEllipse(brush, N(f[3]) - N(f[5]), N(f[4]) - N(f[5]), 2 * N(f[5]), 2 * N(f[5]));
                else if (kind == "line")
                    using (Pen pen = new Pen(color, 2)) g.DrawLine(pen, N(f[3]), N(f[4]), N(f[5]), N(f[6]));
                else if (kind == "text")
                    using (Font font = new Font("Segoe UI", 18, GraphicsUnit.Pixel))
                        g.DrawString(f[5], font, brush, N(f[3]), N(f[4]) - 18);
            }
        }
    }
}

class GameWindow : Form
{
    public readonly Dictionary<Keys, Action> Arrows = new Dictionary<Keys, Action>();

    protected override bool ProcessCmdKey(ref Message message, Keys key)
    {
        Action action;
        if (Arrows.TryGetValue(key, out action)) { action(); return true; }
        return base.ProcessCmdKey(ref message, key);
    }
}

class GuiHost
{
    readonly Action<string> send;
    readonly Dictionary<string, GameWindow> windows = new Dictionary<string, GameWindow>();
    readonly Dictionary<string, FlowLayoutPanel> panels = new Dictionary<string, FlowLayoutPanel>();
    readonly Dictionary<string, Control> controls = new Dictionary<string, Control>();
    readonly Dictionary<string, string> owners = new Dictionary<string, string>();
    readonly Dictionary<string, System.Windows.Forms.Timer> timers = new Dictionary<string, System.Windows.Forms.Timer>();
    readonly HashSet<string> waiting = new HashSet<string>();   // مؤقت لم يرد المفسر عليه بعد

    public GuiHost(Action<string> send) { this.send = send; }

    public void Close()
    {
        foreach (System.Windows.Forms.Timer timer in timers.Values) timer.Dispose();
        timers.Clear();
        foreach (GameWindow window in new List<GameWindow>(windows.Values))
            if (!window.IsDisposed) window.Close();
    }

    static string Plain(string text)
    {
        StringBuilder result = new StringBuilder();
        for (int i = 0; i < text.Length; i++)
        {
            if (text[i] == '\\' && i + 1 < text.Length)
            {
                char c = text[++i];
                result.Append(c == 'n' ? '\n' : c == 't' ? '\t' : c);
            }
            else result.Append(text[i]);
        }
        return result.ToString();
    }

    static string Escape(string text)
    {
        return text.Replace("\\", "\\\\").Replace("\r", "").Replace("\n", "\\n").Replace("\t", "\\t");
    }

    // يرسل محتوى حقول الإدخال أولا ثم الحدث
    void Event(string message)
    {
        foreach (KeyValuePair<string, Control> pair in controls)
            if (pair.Value is TextBox) send("\x1eT " + pair.Key + " " + Escape(pair.Value.Text));
        send("\x1e" + message);
    }

    void Add(string id, string window, Control control)
    {
        if (!panels.ContainsKey(window)) return;
        controls[id] = control;
        owners[id] = window;
        control.Margin = new Padding(8, 4, 8, 4);
        panels[window].Controls.Add(control);
    }

    public void Run(string line)
    {
        string[] f = line.Split('\t');
        for (int i = 0; i < f.Length; i++) f[i] = Plain(f[i]);
        try { Execute(f); }
        catch (Exception e) { Debug.WriteLine(e.Message); }   // أمر ناقص أو نافذة أغلقت
    }

    // ينشئ عنصرا دون وضعه في نافذة
    void Make(string id, string kind, string text)
    {
        Control control = kind == "Label" ? (Control)new Label() : kind == "Button" ? (Control)new Button() : new TextBox();
        control.Text = text;
        control.Width = 260;
        control.Margin = new Padding(8, 4, 8, 4);
        if (kind == "Label") { control.AutoSize = true; control.MaximumSize = new Size(500, 0); }
        if (kind == "Button")
        {
            control.Height = 34;
            control.Click += delegate { Event("C " + id); };
        }
        controls[id] = control;
    }

    // رسالة قصيرة تختفي وحدها
    void Toast(string message)
    {
        Form box = new Form();
        box.FormBorderStyle = FormBorderStyle.FixedToolWindow;
        box.Text = "Pristern";
        box.ClientSize = new Size(360, 70);
        box.StartPosition = FormStartPosition.CenterScreen;
        Label label = new Label();
        label.Text = message;
        label.Dock = DockStyle.Fill;
        label.TextAlign = ContentAlignment.MiddleCenter;
        box.Controls.Add(label);
        System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
        timer.Interval = 2000;
        timer.Tick += delegate { timer.Dispose(); box.Close(); };
        box.Show();
        timer.Start();
    }

    void Execute(string[] f)
    {
        string kind = f[0], id = f[1];
        if (kind == "toast" || kind == "share")
        {
            if (kind == "share")
            {
                if (f[2].Length > 0) Clipboard.SetText(f[2]);
                Toast("Copied: " + f[2]);
            }
            else Toast(f[2]);
        }
        else if (kind == "new") Make(id, f[2], f[3]);
        else if (kind == "box")
        {
            FlowLayoutPanel box = new FlowLayoutPanel();
            box.FlowDirection = f[2] == "Row" ? FlowDirection.LeftToRight : FlowDirection.TopDown;
            box.WrapContents = false;
            box.AutoSize = true;
            box.Margin = new Padding(0);
            panels[id] = box;
            controls[id] = box;
        }
        else if (kind == "add")
        {
            if (panels.ContainsKey(id) && controls.ContainsKey(f[2]))
            {
                panels[id].Controls.Add(controls[f[2]]);
                owners[f[2]] = id;
            }
        }
        else if (kind == "show")
        {
            if (windows.ContainsKey(id) && !windows[id].IsDisposed) windows[id].Show();
        }
        else if (kind == "win")
        {
            GameWindow window = new GameWindow();
            window.Text = f[2];
            window.AutoSize = true;
            window.AutoSizeMode = AutoSizeMode.GrowAndShrink;
            window.MinimumSize = new Size(300, 120);
            window.Font = new Font("Segoe UI", 11);
            FlowLayoutPanel panel = new FlowLayoutPanel();
            panel.FlowDirection = FlowDirection.TopDown;
            panel.WrapContents = false;
            panel.AutoSize = true;
            panel.Padding = new Padding(6);
            window.Controls.Add(panel);
            windows[id] = window;
            panels[id] = panel;
            controls[id] = window;
            bool hidden = f.Length > 3;
            window.FormClosed += delegate
            {
                foreach (KeyValuePair<string, string> pair in owners)
                    if (pair.Value == id && timers.ContainsKey(pair.Key)) timers[pair.Key].Stop();
            };
            if (!hidden) window.Show();
        }
        else if (kind == "Label" || kind == "Button" || kind == "Entry")
        {
            Make(id, kind, f[3]);
            Add(id, f[2], controls[id]);
        }
        else if (kind == "set")
        {
            if (controls.ContainsKey(id)) controls[id].Text = f[2];
        }
        else if (kind == "screen")
        {
            GameScreen screen = new GameScreen();
            screen.Size = new Size(int.Parse(f[3]), int.Parse(f[4]));
            screen.MouseDown += delegate(object sender, MouseEventArgs e)
            {
                if (screen.Tag != null) Event("M " + id + " " + e.X + " " + e.Y);
            };
            Add(id, f[2], screen);
        }
        else if (kind == "draw" || kind == "clear" || kind == "click")
        {
            GameScreen screen = (GameScreen)controls[id];
            if (kind == "click") screen.Tag = "click";
            else
            {
                if (kind == "clear") screen.Shapes.Clear();
                else if (screen.Shapes.Count < 3000) screen.Shapes.Add(f);
                screen.Invalidate();
            }
        }
        else if (kind == "key")
        {
            string key = f[2], window = owners[id];
            Action action = delegate { Event("K " + id + " " + key); };
            Keys code = key == "left" ? Keys.Left : key == "right" ? Keys.Right
                : key == "up" ? Keys.Up : key == "down" ? Keys.Down : Keys.Space;
            windows[window].Arrows[code] = action;
            Button button = new Button();
            button.Text = key;
            button.TabStop = false;
            button.Width = 100;
            button.Click += delegate { action(); };
            panels[window].Controls.Add(button);
        }
        else if (kind == "timer")
        {
            if (timers.ContainsKey(id)) { timers[id].Dispose(); timers.Remove(id); }
            waiting.Remove(id);
            int ms = int.Parse(f[2]);
            if (ms == 0) return;
            System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
            timer.Interval = ms;
            timer.Tick += delegate
            {
                if (waiting.Add(id)) Event("I " + id);
            };
            timers[id] = timer;
            timer.Start();
        }
        else if (kind == "ack") waiting.Remove(id);
    }
}
