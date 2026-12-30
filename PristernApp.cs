// مشغل برامج النوافذ المبنية بـ pristern build: يقرأ البرنامج من نهاية ملفه
// يبنى مع PristernIDLE.cs ليستعمل نوافذه نفسها
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Text;
using System.Threading;
using System.Windows.Forms;

static class AppRunner
{
    [STAThread]
    static void Main()
    {
        Application.EnableVisualStyles();
        Theme.Load();
        if (!HasProgram())
        {
            MessageBox.Show("This file has no program inside.\nUse: pristern build program.ptn", "Pristern");
            return;
        }
        Runner runner = new Runner();
        if (runner.Start()) Application.Run(runner);
    }

    static bool HasProgram()
    {
        using (FileStream file = new FileStream(Application.ExecutablePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        {
            if (file.Length < 16) return false;
            byte[] mark = new byte[8];
            file.Seek(-8, SeekOrigin.End);
            file.Read(mark, 0, 8);
            return Encoding.ASCII.GetString(mark) == "PTNPACK1";
        }
    }
}

class Runner : ApplicationContext
{
    Process process;
    GuiHost gui;
    readonly StringBuilder pending = new StringBuilder();
    StringBuilder command;
    readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
    Form output;
    TextBox text;
    volatile bool ended;
    bool ready, hadWindow;

    public bool Start()
    {
        gui = new GuiHost(Send);
        try
        {
            ProcessStartInfo info = new ProcessStartInfo(Interpreter());
            info.WorkingDirectory = Path.GetDirectoryName(Application.ExecutablePath);
            info.UseShellExecute = false;
            info.CreateNoWindow = true;
            info.RedirectStandardInput = true;
            info.RedirectStandardOutput = true;
            info.StandardOutputEncoding = Encoding.UTF8;
            info.EnvironmentVariables["PRISTERN_GUI"] = "1";
            info.EnvironmentVariables["PRISTERN_BUNDLE"] = Application.ExecutablePath;
            process = Process.Start(info);
        }
        catch (Exception e)
        {
            MessageBox.Show("Cannot start the program: " + e.Message, "Pristern");
            return false;
        }
        Thread reader = new Thread(Read);
        reader.IsBackground = true;
        reader.Start();
        timer.Interval = 30;
        timer.Tick += delegate { Tick(); };
        timer.Start();
        return true;
    }

    static string Interpreter()
    {
        string folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Pristern");
        Directory.CreateDirectory(folder);
        string path = Path.Combine(folder, "pristern-app.exe");
        try
        {
            using (Stream source = Assembly.GetExecutingAssembly().GetManifestResourceStream("pristern.exe"))
            using (FileStream target = File.Create(path))
                source.CopyTo(target);
        }
        catch (IOException)
        {
            if (!File.Exists(path)) throw;   // قيد الاستخدام من برنامج آخر
        }
        return path;
    }

    void Read()
    {
        char[] buffer = new char[4096];
        try
        {
            int count;
            while ((count = process.StandardOutput.Read(buffer, 0, buffer.Length)) > 0)
            {
                bool full;
                lock (pending)
                {
                    pending.Append(buffer, 0, count);
                    full = pending.Length > 100000;
                }
                if (full) Thread.Sleep(100);
            }
        }
        catch (Exception) { }
        ended = true;
    }

    void Tick()
    {
        bool finished = ended;   // يقرأ قبل سحب ما تبقى من الناتج
        Flush();
        bool window = false;
        foreach (Form form in Application.OpenForms)
            if (form != output && form.Visible) window = true;
        if (window) hadWindow = true;
        bool reading = output != null && output.Visible;
        if (!window && !reading && (ready || finished || hadWindow)) Finish();
    }

    void Flush()
    {
        string received;
        lock (pending)
        {
            received = pending.ToString();
            pending.Length = 0;
        }
        StringBuilder shown = new StringBuilder();
        foreach (char c in received)
        {
            if (command == null)
            {
                if (c == '\x1e') command = new StringBuilder();
                else if (c != '\r') shown.Append(c);
            }
            else if (c == '\n')
            {
                string line = command.ToString();
                command = null;
                if (line.StartsWith("ready\t")) ready = true;
                else gui.Run(line);
            }
            else if (c != '\r') command.Append(c);
        }
        if (shown.Length > 0) Show(shown.ToString());
    }

    // نافذة ناتج ptprint، وفيها سطر لإجابة input
    void Show(string more)
    {
        if (output == null)
        {
            output = new Form();
            output.Text = Path.GetFileNameWithoutExtension(Application.ExecutablePath);
            output.Size = new Size(560, 360);
            output.Icon = AppIcon.Value;
            text = new TextBox();
            text.Multiline = true;
            text.ReadOnly = true;
            text.ScrollBars = ScrollBars.Vertical;
            text.Dock = DockStyle.Fill;
            text.Font = new Font("Consolas", 12);
            TextBox answer = new TextBox();
            answer.Dock = DockStyle.Bottom;
            answer.Font = text.Font;
            answer.KeyDown += delegate(object sender, KeyEventArgs e)
            {
                if (e.KeyCode != Keys.Enter) return;
                e.SuppressKeyPress = true;
                text.AppendText(answer.Text + "\r\n");
                Send(answer.Text);
                answer.Clear();
            };
            output.Controls.Add(text);
            output.Controls.Add(answer);
            output.Show();
            answer.Focus();
        }
        if (output.IsDisposed) return;
        if (text.TextLength > 100000) text.Text = text.Text.Substring(text.TextLength - 30000);
        text.AppendText(more.Replace("\n", "\r\n"));
    }

    void Send(string line)
    {
        if (process == null || process.HasExited) return;
        byte[] bytes = new UTF8Encoding(false).GetBytes(line + "\n");
        try
        {
            process.StandardInput.BaseStream.Write(bytes, 0, bytes.Length);
            process.StandardInput.BaseStream.Flush();
        }
        catch (IOException) { }
    }

    void Finish()
    {
        timer.Stop();
        gui.Close();
        try { if (!process.HasExited) process.Kill(); } catch (Exception) { }
        ExitThread();
    }
}
