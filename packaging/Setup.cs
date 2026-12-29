// The setup program of MONNET, and its uninstaller (compiled with UNINSTALLER).
// Written for the C# compiler that is part of Windows, so no installer tool is needed.
//
// It installs for the current user only: no administrator rights, nothing outside
// the chosen folder except the shortcuts and the entry in Windows "Installed apps".
//
//   MONNET-Setup.exe /S            install without a window
//   MONNET-Setup.exe /S /D=<dir>   ... into this folder (must be the last option)
//   Uninstall.exe /S                 remove without a window
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle(App.Name + " Setup")]
[assembly: AssemblyProduct(App.Name)]
[assembly: AssemblyVersion(App.Version + ".0")]

static partial class App
{
    public const string Name = "MONNET";
    public const string Exe = "MONNET.exe";
    public const string FileList = "installed-files.txt";
    // The name until December 2026. The key keeps it, so that this setup finds and
    // replaces an older installation instead of adding a second one.
    public const string OldName = "NetAssay";
    public const string UninstallKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\NetAssay";

    public static string StartMenu { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), Name); } }
    public static string DesktopLink { get { return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), Name + ".lnk"); } }

    // True while the installed program runs: Windows then refuses to open it for writing.
    public static bool IsRunning(string dir)
    {
        return IsLocked(Path.Combine(dir, Exe)) || IsLocked(Path.Combine(dir, OldName + ".exe"));
    }

    static bool IsLocked(string exe)
    {
        if (!File.Exists(exe)) return false;
        try { using (File.Open(exe, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) return false; }
        catch (IOException) { return true; }
    }

    // The shortcuts of an installation made under the old name.
    public static void RemoveOldLinks()
    {
        string programs = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), OldName);
        string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        foreach (string link in new[] { Path.Combine(programs, OldName + ".lnk"), Path.Combine(programs, "Prepare Ubuntu for " + OldName + ".lnk"), Path.Combine(desktop, OldName + ".lnk") })
            if (File.Exists(link)) File.Delete(link);
        if (Directory.Exists(programs) && Directory.GetFileSystemEntries(programs).Length == 0) Directory.Delete(programs);
    }

    // Deletes only the files that the setup wrote, then the folders that are empty.
    public static void RemoveFiles(string dir, IEnumerable<string> files)
    {
        var folders = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        string root = Path.GetFullPath(dir).TrimEnd('\\') + "\\";
        foreach (string f in files)
        {
            string full;
            try { full = Path.GetFullPath(Path.Combine(root, f)); } catch (ArgumentException) { continue; }
            if (!full.StartsWith(root, StringComparison.OrdinalIgnoreCase)) continue;
            if (File.Exists(full)) { File.SetAttributes(full, FileAttributes.Normal); File.Delete(full); }
            for (string d = Path.GetDirectoryName(full); d.Length >= root.Length; d = Path.GetDirectoryName(d)) folders.Add(d);
        }
        var list = new List<string>(folders);
        list.Sort((a, b) => b.Length - a.Length);
        list.Add(root);
        foreach (string d in list)
            if (Directory.Exists(d) && Directory.GetFileSystemEntries(d).Length == 0) Directory.Delete(d);
    }

    public static string[] ReadFileList(string dir)
    {
        string list = Path.Combine(dir, FileList);
        return File.Exists(list) ? File.ReadAllLines(list, Encoding.UTF8) : new string[0];
    }
}

#if !UNINSTALLER
static class Installer
{
    public static string DefaultDir
    {
        get
        {
            using (RegistryKey k = Registry.CurrentUser.OpenSubKey(App.UninstallKey))
            {
                string old = k == null ? null : k.GetValue("InstallLocation") as string;
                if (!string.IsNullOrEmpty(old)) return old;
            }
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Programs", App.Name);
        }
    }

    // Returns null when the folder can be used, otherwise the reason.
    public static string CheckDir(string dir)
    {
        try
        {
            if (!Path.IsPathRooted(dir) || dir.StartsWith(@"\\") || dir.Length < 4 || dir[1] != ':')
                return "Choose a folder on a drive of this PC, for example " + DefaultDir;
            // The Bash scripts are read from Ubuntu, which sees only fixed drives.
            if (new DriveInfo(dir.Substring(0, 1)).DriveType != DriveType.Fixed)
                return "Choose a folder on a built-in drive. Ubuntu cannot read the others.";
            Path.GetFullPath(dir);
        }
        catch (Exception e) { return e.Message; }
        return App.IsRunning(dir) ? App.Name + " is open. Close it and try again." : null;
    }

    public static void Install(string dir, bool desktopLink, Action<int> progress)
    {
        dir = Path.GetFullPath(dir);
        Directory.CreateDirectory(dir);
        var before = new HashSet<string>(App.ReadFileList(dir), StringComparer.OrdinalIgnoreCase);
        var written = new List<string>();
        long bytes = 0;
        using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
        using (var zip = new ZipArchive(s, ZipArchiveMode.Read))
        {
            foreach (ZipArchiveEntry e in zip.Entries) written.Add(e.FullName.Replace('/', '\\'));
            written.Add(App.FileList);
            // First the list: an installation that stops half-way can still be removed.
            var all = new HashSet<string>(before, StringComparer.OrdinalIgnoreCase);
            all.UnionWith(written);
            File.WriteAllLines(Path.Combine(dir, App.FileList), all, Encoding.UTF8);
            int n = 0;
            foreach (ZipArchiveEntry e in zip.Entries)
            {
                string target = Path.Combine(dir, e.FullName.Replace('/', '\\'));
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                e.ExtractToFile(target, true);
                bytes += e.Length;
                if (progress != null) progress(++n * 100 / zip.Entries.Count);
            }
        }
        // Files of an older version that this one no longer has.
        before.ExceptWith(written);
        App.RemoveFiles(dir, before);
        File.WriteAllLines(Path.Combine(dir, App.FileList), written, Encoding.UTF8);

        App.RemoveOldLinks();
        string exe = Path.Combine(dir, App.Exe);
        Directory.CreateDirectory(App.StartMenu);
        Link(Path.Combine(App.StartMenu, App.Name + ".lnk"), exe, dir, "Network Utility Manager");
        Link(Path.Combine(App.StartMenu, "Prepare Ubuntu for MONNET.lnk"), Path.Combine(dir, "Prepare Ubuntu.cmd"), dir, "Installs the Unix tools that MONNET uses");
        if (desktopLink) Link(App.DesktopLink, exe, dir, "Network Utility Manager");

        using (RegistryKey k = Registry.CurrentUser.CreateSubKey(App.UninstallKey))
        {
            string un = "\"" + Path.Combine(dir, "Uninstall.exe") + "\"";
            k.SetValue("DisplayName", App.Name);
            k.SetValue("DisplayVersion", App.Version);
            k.SetValue("DisplayIcon", exe);
            k.SetValue("InstallLocation", dir);
            k.SetValue("UninstallString", un);
            k.SetValue("QuietUninstallString", un + " /S");
            k.SetValue("EstimatedSize", (int)(bytes / 1024), RegistryValueKind.DWord);
            k.SetValue("NoModify", 1, RegistryValueKind.DWord);
            k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
        }
    }

    static void Link(string file, string target, string folder, string description)
    {
        Type type = Type.GetTypeFromProgID("WScript.Shell");
        object shell = Activator.CreateInstance(type);
        object link = type.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, shell, new object[] { file });
        Action<string, string> set = (name, value) => link.GetType().InvokeMember(name, BindingFlags.SetProperty, null, link, new object[] { value });
        set("TargetPath", target);
        set("WorkingDirectory", folder);
        set("Description", description);
        set("IconLocation", Path.Combine(folder, App.Exe) + ",0");
        link.GetType().InvokeMember("Save", BindingFlags.InvokeMethod, null, link, null);
    }

    // Reads the list of Linux systems that Windows keeps; starts nothing.
    public static bool HasUbuntu()
    {
        using (RegistryKey k = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Lxss"))
        {
            if (k == null) return false;
            foreach (string sub in k.GetSubKeyNames())
                using (RegistryKey d = k.OpenSubKey(sub))
                {
                    string name = d == null ? null : d.GetValue("DistributionName") as string;
                    if (name != null && name.StartsWith("Ubuntu", StringComparison.OrdinalIgnoreCase)) return true;
                }
        }
        return false;
    }
}

class Wizard : Form
{
    readonly Label title = new Label(), text = new Label(), folderLabel = new Label(), error = new Label();
    readonly TextBox folder = new TextBox();
    readonly Button browse = new Button(), next = new Button(), cancel = new Button(), prepare = new Button();
    readonly CheckBox check = new CheckBox();
    readonly ProgressBar bar = new ProgressBar();
    bool installing, done;

    public Wizard()
    {
        SuspendLayout();
        AutoScaleDimensions = new SizeF(96, 96);
        AutoScaleMode = AutoScaleMode.Dpi;
        Font = new Font("Segoe UI", 9.75f);
        Text = App.Name + " Setup";
        BackColor = Color.White;
        ForeColor = Color.FromArgb(28, 36, 56);
        ClientSize = new Size(560, 350);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location);

        var picture = new PictureBox { Bounds = new Rectangle(32, 30, 48, 48), SizeMode = PictureBoxSizeMode.Zoom };
        using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("logo.png")) picture.Image = new Bitmap(s);
        title.Bounds = new Rectangle(94, 34, 440, 40);
        title.Font = new Font("Segoe UI Semibold", 17f);
        title.TextAlign = ContentAlignment.MiddleLeft;
        text.Bounds = new Rectangle(32, 96, 496, 72);
        folderLabel.Bounds = new Rectangle(32, 176, 300, 20);
        folderLabel.Text = "&Folder";
        folder.Bounds = new Rectangle(32, 198, 396, 25);
        browse.Bounds = new Rectangle(436, 196, 92, 29);
        browse.Text = "&Browse...";
        check.Bounds = new Rectangle(32, 234, 496, 24);
        bar.Bounds = new Rectangle(32, 200, 496, 14);
        prepare.Bounds = new Rectangle(32, 190, 170, 32);
        prepare.Text = "&Prepare Ubuntu...";
        error.Bounds = new Rectangle(32, 262, 496, 24);
        error.ForeColor = Color.FromArgb(185, 28, 28);

        var foot = new Panel { Bounds = new Rectangle(0, 290, 560, 60), BackColor = Color.FromArgb(243, 245, 249) };
        next.Bounds = new Rectangle(324, 14, 100, 32);
        cancel.Bounds = new Rectangle(432, 14, 96, 32);
        cancel.Text = "Cancel";
        foot.Controls.AddRange(new Control[] { next, cancel });
        foreach (Button b in new[] { browse, next, cancel, prepare }) { b.FlatStyle = FlatStyle.System; b.UseVisualStyleBackColor = true; }
        Controls.AddRange(new Control[] { picture, title, text, folderLabel, folder, browse, check, bar, prepare, error, foot });
        AcceptButton = next;
        CancelButton = cancel;

        browse.Click += delegate
        {
            using (var d = new FolderBrowserDialog { Description = "Folder for " + App.Name, SelectedPath = folder.Text })
                if (d.ShowDialog(this) == DialogResult.OK)
                    folder.Text = Path.GetFileName(d.SelectedPath).Equals(App.Name, StringComparison.OrdinalIgnoreCase) ? d.SelectedPath : Path.Combine(d.SelectedPath, App.Name);
        };
        next.Click += delegate { if (done) Finish(); else Start(); };
        cancel.Click += delegate { Close(); };
        prepare.Click += delegate { Open("Prepare Ubuntu.cmd"); };
        FormClosing += delegate(object s, FormClosingEventArgs e) { if (installing) e.Cancel = true; };
        ShowStart();
        ResumeLayout(false);
        PerformLayout();
    }

    void ShowStart()
    {
        title.Text = "Install " + App.Name + " " + App.Version;
        text.Text = App.Name + " shows the state of your network with Unix tools that run in Ubuntu. "
            + "It is installed only for you and needs no administrator rights. Qt is included.";
        folder.Text = Installer.DefaultDir;
        check.Text = "Put a shortcut on the &desktop";
        check.Checked = true;
        next.Text = "&Install";
        bar.Visible = prepare.Visible = false;
    }

    void Start()
    {
        string dir = folder.Text.Trim(), problem = Installer.CheckDir(dir);
        error.Text = problem ?? "";
        if (problem != null) return;
        bool link = check.Checked;
        installing = true;
        folderLabel.Visible = folder.Visible = browse.Visible = check.Visible = false;
        bar.Visible = true;
        next.Enabled = cancel.Enabled = false;
        title.Text = "Installing " + App.Name;
        text.Text = "Copying files to " + dir;
        var work = new BackgroundWorker { WorkerReportsProgress = true };
        // The shortcuts need a thread of the STA kind, so the work is done in one.
        work.DoWork += delegate
        {
            Exception failed = null;
            var t = new Thread(() => { try { Installer.Install(dir, link, work.ReportProgress); } catch (Exception e) { failed = e; } });
            t.SetApartmentState(ApartmentState.STA);
            t.Start();
            t.Join();
            if (failed != null) throw failed;
        };
        work.ProgressChanged += delegate(object s, ProgressChangedEventArgs e) { bar.Value = e.ProgressPercentage; };
        work.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
        {
            installing = false;
            next.Enabled = cancel.Enabled = true;
            if (e.Error == null) { ShowDone(Installer.HasUbuntu()); return; }
            ShowStart();
            folderLabel.Visible = folder.Visible = browse.Visible = check.Visible = true;
            folder.Text = dir;
            error.Text = "Not installed: " + e.Error.Message;
        };
        work.RunWorkerAsync();
    }

    public void ShowDone(bool ubuntu)
    {
        done = true;
        bar.Visible = cancel.Visible = folderLabel.Visible = folder.Visible = browse.Visible = false;
        error.Text = "";
        title.Text = App.Name + " is installed";
        text.Text = ubuntu
            ? "Ubuntu was found on this PC. If MONNET has not been used here before, press Prepare Ubuntu once. It installs the Unix tools and asks for your Ubuntu password."
            : "One step is missing: Ubuntu is not installed on this PC, and MONNET measures with its tools. Press Prepare Ubuntu and follow the window that opens. Windows may have to restart.";
        prepare.Visible = check.Visible = true;
        check.Text = "&Open " + App.Name + " now";
        check.Checked = ubuntu;
        next.Text = "&Finish";
        next.Left = cancel.Left;
        next.Width = cancel.Width;
    }

    void Open(string file)
    {
        string dir = Path.GetFullPath(folder.Text.Trim());
        try { Process.Start(new ProcessStartInfo(Path.Combine(dir, file)) { WorkingDirectory = dir, UseShellExecute = true }); }
        catch (Win32Exception e) { error.Text = e.Message; }
    }

    void Finish()
    {
        if (check.Checked) Open(App.Exe);
        Close();
    }
}
#endif

static class Program
{
    static bool Has(string[] args, string option)
    {
        return Array.Exists(args, a => a.Equals(option, StringComparison.OrdinalIgnoreCase));
    }

    [STAThread]
    static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        bool silent = Has(args, "/S");
        try
        {
#if UNINSTALLER
            return Uninstall(args, silent);
#else
            if (!silent) { Application.Run(new Wizard()); return 0; }
            string dir = Installer.DefaultDir;
            int at = Array.FindIndex(args, a => a.StartsWith("/D=", StringComparison.OrdinalIgnoreCase));
            if (at >= 0) dir = string.Join(" ", args, at, args.Length - at).Substring(3);
            if (Installer.CheckDir(dir) != null) return 2;
            Installer.Install(dir, !Has(args, "/NODESKTOP"), null);
            return 0;
#endif
        }
        catch (Exception e)
        {
            if (!silent) MessageBox.Show(e.Message, App.Name, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

#if UNINSTALLER
    static int Uninstall(string[] args, bool silent)
    {
        string self = Assembly.GetExecutingAssembly().Location;
        int from = Array.IndexOf(args, "/from");
        if (from < 0)
        {
            string here = Path.GetDirectoryName(self);
            if (!silent && MessageBox.Show("Remove " + App.Name + " from this PC?\n\nYour saved hosts, results and captures are kept. Ubuntu is not changed.",
                    App.Name, MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return 1;
            if (App.IsRunning(here))
            {
                if (!silent) MessageBox.Show(App.Name + " is open. Close it and try again.", App.Name, MessageBoxButtons.OK, MessageBoxIcon.Information);
                return 2;
            }
            // A running program cannot delete itself: a copy in the temporary folder does it.
            string copy = Path.Combine(Path.GetTempPath(), "MONNET-Uninstall-" + Guid.NewGuid().ToString("N") + ".exe");
            File.Copy(self, copy);
            Process.Start(new ProcessStartInfo(copy, (silent ? "/S " : "") + "/from \"" + here + "\" " + Process.GetCurrentProcess().Id) { UseShellExecute = false, WorkingDirectory = Path.GetTempPath() });
            return 0;
        }
        string dir = args[from + 1];
        try { Process.GetProcessById(int.Parse(args[from + 2])).WaitForExit(15000); } catch (ArgumentException) { }
        string[] files = App.ReadFileList(dir);
        if (files.Length == 0) throw new FileNotFoundException("The list of installed files is missing in " + dir + ". Nothing was removed.");
        App.RemoveFiles(dir, files);
        foreach (string link in new[] { Path.Combine(App.StartMenu, App.Name + ".lnk"), Path.Combine(App.StartMenu, "Prepare Ubuntu for MONNET.lnk"), App.DesktopLink })
            if (File.Exists(link)) File.Delete(link);
        if (Directory.Exists(App.StartMenu) && Directory.GetFileSystemEntries(App.StartMenu).Length == 0) Directory.Delete(App.StartMenu);
        Registry.CurrentUser.DeleteSubKeyTree(App.UninstallKey, false);
        if (!silent) MessageBox.Show(App.Name + " was removed.", App.Name, MessageBoxButtons.OK, MessageBoxIcon.Information);
        // The copy removes itself a moment after it has ended.
        Process.Start(new ProcessStartInfo("cmd.exe", "/d /c ping -n 3 127.0.0.1 >nul & del \"" + self + "\"") { CreateNoWindow = true, UseShellExecute = false });
        return 0;
    }
#endif
}
