// Pristern IDLE: نافذة Shell ومحرر ملفات مثل Python IDLE
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

static class App
{
    public static string Core;              // مسار المفسر المضمّن
    public static ShellForm Shell;

    [STAThread]
    static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        try { Core = Extract(); }
        catch (Exception e) { MessageBox.Show(e.Message, "Pristern IDLE"); return; }
        Shell = new ShellForm();
        if (args.Length > 0 && File.Exists(args[0])) new EditorForm(args[0]).Show();
        Application.Run(Shell);
    }

    static string Extract()
    {
        string folder = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Pristern");
        Directory.CreateDirectory(folder);
        using (Stream source = Assembly.GetExecutingAssembly().GetManifestResourceStream("pristern.exe"))
        {
            byte[] data = new byte[source.Length];
            int done = 0;
            while (done < data.Length) done += source.Read(data, done, data.Length - done);
            string target = Path.Combine(folder, "core-" + data.Length + ".exe");
            try { File.WriteAllBytes(target, data); }
            catch (IOException) { if (!File.Exists(target)) throw; }
            return target;
        }
    }

    public static Font CodeFont() { return new Font("Consolas", 12f); }

    public static RichTextBox Box()
    {
        RichTextBox box = new RichTextBox();
        box.Dock = DockStyle.Fill;
        box.Font = CodeFont();
        box.AcceptsTab = true;
        box.WordWrap = false;
        box.DetectUrls = false;
        box.BorderStyle = BorderStyle.None;
        return box;
    }

    public static ToolStripMenuItem Item(string text, Keys keys, EventHandler action)
    {
        ToolStripMenuItem item = new ToolStripMenuItem(text, null, action);
        item.ShortcutKeys = keys;
        return item;
    }

    public static string Indent(string line)
    {
        string spaces = Regex.Match(line, "^[ \t]*").Value;
        return line.TrimEnd().EndsWith(":") ? spaces + "    " : spaces;
    }

    public static void OpenDialog()
    {
        using (OpenFileDialog dialog = new OpenFileDialog())
        {
            dialog.Filter = "Pristern (*.ptn)|*.ptn|All files|*.*";
            if (dialog.ShowDialog() == DialogResult.OK) new EditorForm(dialog.FileName).Show();
        }
    }
}

class ShellForm : Form
{
    readonly RichTextBox box = App.Box();
    Process process;
    int inputStart;                        // بداية ما يكتبه المستخدم
    int generation;                        // لتجاهل ناتج العملية القديمة
    readonly List<string> history = new List<string>();
    int historyAt;

    public ShellForm()
    {
        Text = "Pristern IDLE Shell";
        ClientSize = new Size(800, 500);
        MenuStrip menu = new MenuStrip();
        ToolStripMenuItem file = new ToolStripMenuItem("File");
        file.DropDownItems.Add(App.Item("New File", Keys.Control | Keys.N, delegate { new EditorForm(null).Show(); }));
        file.DropDownItems.Add(App.Item("Open...", Keys.Control | Keys.O, delegate { App.OpenDialog(); }));
        file.DropDownItems.Add(App.Item("Exit", Keys.Alt | Keys.F4, delegate { Close(); }));
        ToolStripMenuItem shell = new ToolStripMenuItem("Shell");
        shell.DropDownItems.Add(App.Item("Restart Shell", Keys.Control | Keys.F6, delegate { Start(null); }));
        menu.Items.Add(file);
        menu.Items.Add(shell);
        Controls.Add(box);
        Controls.Add(menu);
        MainMenuStrip = menu;
        box.KeyDown += OnKey;
        box.KeyPress += OnType;
        Shown += delegate { Start(null); box.Focus(); };
        FormClosed += delegate { Stop(); };
    }

    void Stop()
    {
        generation++;
        if (process == null) return;
        try { if (!process.HasExited) process.Kill(); } catch (Exception) { }
        process = null;
    }

    // يشغل المفسر من جديد، ومع ملف ينفذه أولًا ثم يبقى في الوضع التفاعلي
    public void Start(string path)
    {
        Stop();
        ProcessStartInfo info = new ProcessStartInfo(App.Core);
        if (path != null)
        {
            info.Arguments = "-i \"" + Path.GetFileName(path) + "\"";
            info.WorkingDirectory = Path.GetDirectoryName(path);
            Append("\n=============== RESTART: " + path + " ===============\n");
        }
        else
        {
            info.WorkingDirectory = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
            if (box.TextLength > 0) Append("\n=============== RESTART: Shell ===============\n");
        }
        info.UseShellExecute = false;
        info.CreateNoWindow = true;
        info.RedirectStandardInput = true;
        info.RedirectStandardOutput = true;
        info.StandardOutputEncoding = new UTF8Encoding(false);
        process = Process.Start(info);
        StreamReader output = process.StandardOutput;
        int mine = generation;
        Thread reader = new Thread(delegate ()
        {
            char[] buffer = new char[4096];
            try
            {
                int count;
                while ((count = output.Read(buffer, 0, buffer.Length)) > 0)
                {
                    string text = new string(buffer, 0, count).Replace("\r", "");
                    Invoke((Action)delegate { if (mine == generation) Append(text); });
                    Thread.Sleep(5);
                }
                Invoke((Action)delegate { if (mine == generation) Append("\n[انتهى المفسر. اضغط Ctrl+F6 لإعادة تشغيله]\n"); });
            }
            catch (Exception) { }
        });
        reader.IsBackground = true;
        reader.Start();
    }

    void Append(string text)
    {
        if (box.TextLength > 200000) { box.Select(0, 100000); box.SelectedText = ""; }
        box.Select(box.TextLength, 0);
        box.SelectionColor = text.StartsWith("Error") || text.Contains("\nError on line")
            ? Color.Firebrick : Color.MidnightBlue;
        box.AppendText(text);
        inputStart = box.TextLength;
        box.SelectionColor = Color.Black;
        box.ScrollToCaret();
    }

    void SetInput(string text)
    {
        box.Select(inputStart, box.TextLength - inputStart);
        box.SelectedText = text;
    }

    void OnType(object sender, KeyPressEventArgs e)
    {
        if (!char.IsControl(e.KeyChar) && box.SelectionStart < inputStart)
        {
            box.Select(box.TextLength, 0);
            box.SelectionColor = Color.Black;
        }
    }

    void OnKey(object sender, KeyEventArgs e)
    {
        bool before = box.SelectionStart < inputStart;
        if (e.KeyCode == Keys.Enter)
        {
            e.SuppressKeyPress = true;
            string line = box.Text.Substring(inputStart);
            box.AppendText("\n");
            inputStart = box.TextLength;
            if (line.Trim().Length > 0) history.Add(line);
            historyAt = history.Count;
            Send(line);
            string next = App.Indent(line);      // مسافة بادئة تلقائية داخل الكتلة
            if (next.Length > 0 && line.Trim().Length > 0) { box.SelectionColor = Color.Black; box.AppendText(next); }
        }
        else if (e.Control && e.KeyCode == Keys.V)
        {
            e.SuppressKeyPress = true;
            if (before) box.Select(box.TextLength, 0);
            box.SelectedText = Clipboard.GetText().Replace("\r", "").Split('\n')[0];
        }
        else if (e.Alt && (e.KeyCode == Keys.P || e.KeyCode == Keys.N) && history.Count > 0)
        {
            e.SuppressKeyPress = true;
            historyAt = Math.Max(0, Math.Min(history.Count - 1, historyAt + (e.KeyCode == Keys.P ? -1 : 1)));
            SetInput(history[historyAt]);
        }
        else if (e.KeyCode == Keys.Tab)
        {
            e.SuppressKeyPress = true;
            if (!before) box.SelectedText = "    ";
        }
        else if (e.KeyCode == Keys.Back && (before || (box.SelectionStart == inputStart && box.SelectionLength == 0)))
            e.SuppressKeyPress = true;
        else if ((e.KeyCode == Keys.Delete || (e.Control && e.KeyCode == Keys.X)) && before)
            e.SuppressKeyPress = true;
    }

    void Send(string line)
    {
        if (process == null || process.HasExited) return;
        byte[] data = new UTF8Encoding(false).GetBytes(line + "\n");
        try
        {
            process.StandardInput.BaseStream.Write(data, 0, data.Length);
            process.StandardInput.BaseStream.Flush();
        }
        catch (IOException) { }
    }
}

class EditorForm : Form
{
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr window, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")]
    static extern IntPtr SendMessage(IntPtr window, int message, IntPtr w, ref Point l);

    static readonly Regex Parts = new Regex(
        "(?<com>#[^\n]*)|(?<str>f?\"[^\"\n]*\"?|f?'[^'\n]*'?)|" +
        "(?<key>\\b(let|if|elif|else|while|for|break|continue|def|return|class|import|in|not|and|or|try|except|as|True|False|self|super)\\b)|" +
        "(?<fn>\\b(ptprint|input|len|int|float|str|sum|min|max|abs|round)\\b)|(?<num>\\b\\d+(\\.\\d+)?\\b)");

    readonly RichTextBox box = App.Box();
    readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
    readonly Stack<string> undo = new Stack<string>();
    string last = "";
    string path;
    bool changed, painting;

    public EditorForm(string file)
    {
        ClientSize = new Size(700, 500);
        MenuStrip menu = new MenuStrip();
        ToolStripMenuItem files = new ToolStripMenuItem("File");
        files.DropDownItems.Add(App.Item("New File", Keys.Control | Keys.N, delegate { new EditorForm(null).Show(); }));
        files.DropDownItems.Add(App.Item("Open...", Keys.Control | Keys.O, delegate { App.OpenDialog(); }));
        files.DropDownItems.Add(App.Item("Save", Keys.Control | Keys.S, delegate { Save(false); }));
        files.DropDownItems.Add(App.Item("Save As...", Keys.Control | Keys.Shift | Keys.S, delegate { Save(true); }));
        files.DropDownItems.Add(App.Item("Close", Keys.Control | Keys.W, delegate { Close(); }));
        ToolStripMenuItem edit = new ToolStripMenuItem("Edit");
        edit.DropDownItems.Add(App.Item("Undo", Keys.Control | Keys.Z, delegate { Undo(); }));
        ToolStripMenuItem run = new ToolStripMenuItem("Run");
        run.DropDownItems.Add(App.Item("Run Module", Keys.F5, delegate { Run(); }));
        menu.Items.Add(files);
        menu.Items.Add(edit);
        menu.Items.Add(run);
        Controls.Add(box);
        Controls.Add(menu);
        MainMenuStrip = menu;

        if (file != null)
        {
            path = Path.GetFullPath(file);
            box.Text = File.ReadAllText(path, Encoding.UTF8).Replace("\r", "");
        }
        last = box.Text;
        UpdateTitle();
        timer.Interval = 300;
        timer.Tick += delegate { timer.Stop(); Colorize(); };
        box.TextChanged += delegate
        {
            if (painting || box.Text == last) return;
            undo.Push(last);
            last = box.Text;
            changed = true;
            UpdateTitle();
            timer.Stop();
            timer.Start();
        };
        box.KeyDown += OnKey;
        Shown += delegate { Colorize(); box.Focus(); };
        FormClosing += OnClose;
    }

    void UpdateTitle()
    {
        Text = (changed ? "*" : "") + (path == null ? "untitled" : path) + " - Pristern IDLE";
    }

    void OnKey(object sender, KeyEventArgs e)
    {
        if (e.KeyCode == Keys.Enter)
        {
            e.SuppressKeyPress = true;
            string before = box.Text.Substring(0, box.SelectionStart);
            string line = before.Substring(before.LastIndexOf('\n') + 1);
            box.SelectedText = "\n" + App.Indent(line);
        }
        else if (e.KeyCode == Keys.Tab)
        {
            e.SuppressKeyPress = true;
            box.SelectedText = "    ";
        }
        else if (e.Control && e.KeyCode == Keys.V)
        {
            e.SuppressKeyPress = true;
            box.SelectedText = Clipboard.GetText().Replace("\r", "");
        }
    }

    void Undo()
    {
        if (undo.Count == 0) return;
        int caret = box.SelectionStart;
        painting = true;
        box.Text = last = undo.Pop();
        painting = false;
        box.SelectionStart = Math.Min(caret, box.TextLength);
        changed = true;
        UpdateTitle();
        Colorize();
    }

    void Color_(int start, int length, Color color)
    {
        box.Select(start, length);
        box.SelectionColor = color;
    }

    void Colorize()
    {
        if (box.TextLength > 100000) return;
        painting = true;
        int start = box.SelectionStart, length = box.SelectionLength;
        Point scroll = Point.Empty;
        SendMessage(box.Handle, 0x4DD, IntPtr.Zero, ref scroll);      // موضع التمرير
        SendMessage(box.Handle, 0x000B, IntPtr.Zero, IntPtr.Zero);    // إيقاف الرسم
        Color_(0, box.TextLength, Color.Black);
        foreach (Match m in Parts.Matches(box.Text))
        {
            Color color = m.Groups["com"].Success ? Color.Firebrick
                : m.Groups["str"].Success ? Color.Green
                : m.Groups["key"].Success ? Color.DarkOrange
                : m.Groups["fn"].Success ? Color.Purple : Color.Teal;
            Color_(m.Index, m.Length, color);
        }
        box.Select(start, length);
        SendMessage(box.Handle, 0x4DE, IntPtr.Zero, ref scroll);
        SendMessage(box.Handle, 0x000B, (IntPtr)1, IntPtr.Zero);
        box.Invalidate();
        painting = false;
    }

    bool Save(bool choose)
    {
        if (path == null || choose)
        {
            using (SaveFileDialog dialog = new SaveFileDialog())
            {
                dialog.Filter = "Pristern (*.ptn)|*.ptn";
                dialog.DefaultExt = "ptn";
                if (dialog.ShowDialog() != DialogResult.OK) return false;
                path = dialog.FileName;
            }
        }
        try { File.WriteAllText(path, box.Text, new UTF8Encoding(false)); }
        catch (Exception e) { MessageBox.Show(e.Message, "Save"); return false; }
        changed = false;
        UpdateTitle();
        return true;
    }

    void Run()
    {
        if ((changed || path == null) && !Save(false)) return;
        App.Shell.Start(path);
        App.Shell.Activate();
    }

    void OnClose(object sender, FormClosingEventArgs e)
    {
        if (!changed) return;
        DialogResult answer = MessageBox.Show("Save changes?", "Pristern IDLE", MessageBoxButtons.YesNoCancel);
        if (answer == DialogResult.Cancel || (answer == DialogResult.Yes && !Save(false))) e.Cancel = true;
    }
}
