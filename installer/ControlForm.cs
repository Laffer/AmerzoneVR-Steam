using Microsoft.Win32;
using System.Diagnostics;
using System.Drawing.Drawing2D;
using System.IO.Compression;
using System.Reflection;
using System.Text.RegularExpressions;

namespace AmerzoneVR.Control;

internal sealed class ControlForm : Form
{
    private readonly Color ink = Color.FromArgb(14, 23, 21);
    private readonly Color panel = Color.FromArgb(22, 34, 31);
    private readonly Color muted = Color.FromArgb(166, 177, 166);
    private readonly Color gold = Color.FromArgb(211, 165, 91);
    private readonly TextBox gamePath = new();
    private readonly Label gameStatus = new();
    private readonly Label notice = new();
    private readonly RichTextBox output = new();
    private readonly Button setupButton = new();
    private readonly Button launchButton = new();
    private readonly Button browseButton = new();
    private readonly Button detectButton = new();
    private readonly Button collectLogsButton = new();
    private readonly Button uninstallButton = new();
    private Process? activeProcess;

    // A single-file .NET app extracts its assemblies under %TEMP% when
    // IncludeAllContentForSelfExtract is enabled. Scripts and DLLs remain beside
    // the actual launcher, so resolve the package folder from the executable path.
    private string ModRoot => Path.GetDirectoryName(Environment.ProcessPath ?? Assembly.GetExecutingAssembly().Location)
        ?? AppContext.BaseDirectory;

    public ControlForm()
    {
        Text = "Amerzone VR · Explorer's Edition";
        Icon = System.Drawing.Icon.ExtractAssociatedIcon(Environment.ProcessPath ?? Application.ExecutablePath) ?? SystemIcons.Application;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(1160, 740);
        MinimumSize = new Size(1180, 720);
        BackColor = ink;
        ForeColor = Color.WhiteSmoke;
        Font = new Font("Segoe UI", 10f);

        var artwork = CreateArtworkPanel();
        Controls.Add(artwork);
        BuildControls();
        DetectGame();

        if (Environment.GetCommandLineArgs().Any(a => a.Equals("--setup", StringComparison.OrdinalIgnoreCase)))
            Shown += (_, _) => StartScript("Setup.ps1");
    }

    private Panel CreateArtworkPanel()
    {
        var art = new Panel { Dock = DockStyle.Left, Width = 440, BackColor = Color.FromArgb(18, 30, 25) };
        var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("AmerzoneVR.Control.assets.amerzone-keyart.jpg");
        if (stream != null)
        {
            using (stream) art.BackgroundImage = Image.FromStream(stream);
            art.BackgroundImageLayout = ImageLayout.Zoom;
        }
        art.Paint += (_, e) =>
        {
            using var shade = new LinearGradientBrush(new Rectangle(0, 0, art.Width, art.Height),
                Color.FromArgb(12, 0, 0, 0), Color.FromArgb(215, 8, 15, 13), LinearGradientMode.Vertical);
            e.Graphics.FillRectangle(shade, 0, 0, art.Width, art.Height);
            using var topShade = new LinearGradientBrush(new Rectangle(0, 0, art.Width, art.Height / 2),
                Color.FromArgb(90, 0, 0, 0), Color.FromArgb(0, 0, 0, 0), LinearGradientMode.Vertical);
            e.Graphics.FillRectangle(topShade, 0, 0, art.Width, art.Height / 2);
        };

        var edition = new Label
        {
            Text = "VR COMMUNITY EDITION", AutoSize = true, ForeColor = gold,
            Font = new Font("Segoe UI Semibold", 9f, FontStyle.Bold), BackColor = Color.Transparent,
            Location = new Point(32, 596), Anchor = AnchorStyles.Left | AnchorStyles.Bottom
        };
        var tagline = new Label
        {
            Text = "RETURN TO THE WILD.", AutoSize = false, Height = 42, Width = 400,
            ForeColor = Color.White, Font = new Font("Georgia", 16f, FontStyle.Regular), BackColor = Color.Transparent,
            Location = new Point(28, 618), Anchor = AnchorStyles.Left | AnchorStyles.Bottom
        };
        var line = new Panel { Height = 2, Width = 70, BackColor = gold, Location = new Point(32, 668), Anchor = AnchorStyles.Left | AnchorStyles.Bottom };
        art.Controls.AddRange([edition, tagline, line]);
        art.Resize += (_, _) =>
        {
            edition.Top = art.Height - 108;
            tagline.Top = art.Height - 84;
            line.Top = art.Height - 32;
        };
        return art;
    }

    private void BuildControls()
    {
        var main = new Panel { Dock = DockStyle.Fill, BackColor = ink };
        Controls.Add(main);
        main.BringToFront();

        var title = new Label { Text = "AMERZONE  /  VR", AutoSize = true, ForeColor = Color.White, Font = new Font("Segoe UI Semibold", 21f, FontStyle.Bold), Location = new Point(42, 30) };
        var productVersion = Assembly.GetExecutingAssembly().GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion ?? "local";
        productVersion = productVersion.Split('+')[0];
        var version = new Label { Text = $"v{productVersion}  ·  STEAM  ·  GOG", AutoSize = true, ForeColor = gold, Font = new Font("Segoe UI Semibold", 9f, FontStyle.Bold), Location = new Point(45, 82) };
        var intro = new Label { Text = "Set up once. Then step into the expedition.", AutoSize = true, ForeColor = muted, Location = new Point(45, 110) };
        main.Controls.AddRange([title, version, intro]);

        var badge = new Label { Text = "OPENXR", AutoSize = true, ForeColor = Color.FromArgb(195, 220, 196), BackColor = Color.FromArgb(34, 54, 43), Padding = new Padding(10, 5, 10, 5), Location = new Point(520, 37), Anchor = AnchorStyles.Top | AnchorStyles.Right };
        main.Controls.Add(badge);

        var card = new Panel { Location = new Point(42, 155), Size = new Size(636, 172), BackColor = panel, Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right, Padding = new Padding(18) };
        main.Controls.Add(card);
        var cardTitle = new Label { Text = "GAME INSTALLATION", AutoSize = true, ForeColor = gold, Font = new Font("Segoe UI Semibold", 9f, FontStyle.Bold), Location = new Point(18, 16) };
        var help = new Label { Text = "Select your Amerzone game folder or executable.", AutoSize = true, ForeColor = muted, Location = new Point(18, 44) };
        gamePath.SetBounds(18, 75, 440, 38);
        gamePath.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
        gamePath.BackColor = Color.FromArgb(12, 20, 18);
        gamePath.ForeColor = Color.WhiteSmoke;
        gamePath.BorderStyle = BorderStyle.FixedSingle;
        gamePath.Font = new Font("Segoe UI", 10f);
        browseButton.Text = "BROWSE";
        StyleButton(browseButton, false);
        browseButton.SetBounds(470, 74, 128, 40);
        browseButton.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        browseButton.Click += (_, _) => BrowseGame();
        gameStatus.Text = "Searching for installed copies…";
        gameStatus.AutoSize = true;
        gameStatus.ForeColor = muted;
        gameStatus.Location = new Point(18, 127);
        detectButton.Text = "SCAN AGAIN";
        detectButton.FlatStyle = FlatStyle.Flat;
        detectButton.FlatAppearance.BorderSize = 0;
        detectButton.BackColor = panel;
        detectButton.ForeColor = gold;
        detectButton.Font = new Font("Segoe UI Semibold", 8.5f, FontStyle.Bold);
        detectButton.Size = new Size(110, 26);
        detectButton.Location = new Point(488, 122);
        detectButton.Anchor = AnchorStyles.Top | AnchorStyles.Right;
        detectButton.Click += (_, _) => DetectGame();
        card.Controls.AddRange([cardTitle, help, gamePath, browseButton, gameStatus, detectButton]);

        setupButton.Text = "PREPARE INSTALLATION";
        StyleButton(setupButton, false);
        setupButton.SetBounds(42, 340, 305, 58);
        setupButton.Anchor = AnchorStyles.Top | AnchorStyles.Left;
        setupButton.Click += (_, _) => StartScript("Setup.ps1");
        launchButton.Text = "LAUNCH IN VR  〉";
        StyleButton(launchButton, true);
        launchButton.SetBounds(365, 340, 313, 58);
        launchButton.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
        launchButton.Click += (_, _) => StartScript("Launch.ps1");
        main.Controls.AddRange([setupButton, launchButton]);

        notice.Text = "Steam and GOG are checked against known game-file signatures. GOG launch has not been runtime-tested here.";
        notice.ForeColor = muted;
        notice.Font = new Font("Segoe UI", 8.8f);
        notice.AutoSize = false;
        notice.SetBounds(44, 410, 634, 42);
        notice.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;
        main.Controls.Add(notice);

        var logTitle = new Label { Text = "EXPEDITION LOG", AutoSize = true, ForeColor = gold, Font = new Font("Segoe UI Semibold", 9f, FontStyle.Bold), Location = new Point(44, 462), Anchor = AnchorStyles.Top | AnchorStyles.Left };
        collectLogsButton.Text = "COLLECT LOGS";
        StyleButton(collectLogsButton, false);
        collectLogsButton.Font = new Font("Segoe UI Semibold", 8.5f, FontStyle.Bold);
        collectLogsButton.SetBounds(0, 454, 132, 30);
        collectLogsButton.Click += (_, _) => CollectLogs();
        uninstallButton.Text = "UNINSTALL";
        StyleButton(uninstallButton, false);
        uninstallButton.Font = new Font("Segoe UI Semibold", 8.5f, FontStyle.Bold);
        uninstallButton.SetBounds(0, 454, 118, 30);
        uninstallButton.Click += (_, _) => Uninstall();
        var toolsTip = new ToolTip();
        toolsTip.SetToolTip(collectLogsButton, "Create a ZIP with mod logs and available game logs on your Desktop.");
        toolsTip.SetToolTip(uninstallButton, "Move this extracted mod folder to the Recycle Bin. Game files and saves are kept.");
        output.SetBounds(42, 488, 636, 144);
        output.Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right;
        output.BackColor = Color.FromArgb(10, 17, 15);
        output.ForeColor = Color.FromArgb(199, 210, 198);
        output.BorderStyle = BorderStyle.None;
        output.Font = new Font("Consolas", 9f);
        output.ReadOnly = true;
        output.WordWrap = true;
        output.Text = "Ready. Connect your headset and start your OpenXR runtime before launching.";
        main.Controls.AddRange([logTitle, output, collectLogsButton, uninstallButton]);

        void LayoutMain()
        {
            var width = Math.Max(600, main.ClientSize.Width - 84);
            card.Width = width;
            notice.Width = width;
            output.Width = width;
            launchButton.Width = Math.Max(220, width - setupButton.Width - 18);
            launchButton.Left = width + 42 - launchButton.Width;
            badge.Left = width + 42 - badge.Width;
            collectLogsButton.Left = width + 42 - collectLogsButton.Width;
            uninstallButton.Left = collectLogsButton.Left - uninstallButton.Width - 8;
        }
        main.ClientSizeChanged += (_, _) => LayoutMain();
        LayoutMain();
        main.PerformLayout();
    }

    private void StyleButton(Button button, bool primary)
    {
        button.FlatStyle = FlatStyle.Flat;
        button.FlatAppearance.BorderSize = primary ? 0 : 1;
        button.FlatAppearance.BorderColor = Color.FromArgb(91, 112, 93);
        button.BackColor = primary ? Color.FromArgb(164, 119, 57) : Color.FromArgb(28, 43, 37);
        button.ForeColor = Color.White;
        button.Font = new Font("Segoe UI Semibold", 9.5f, FontStyle.Bold);
        button.Cursor = Cursors.Hand;
        button.FlatAppearance.MouseOverBackColor = primary ? Color.FromArgb(184, 137, 71) : Color.FromArgb(42, 61, 50);
    }

    private void BrowseGame()
    {
        using var dialog = new OpenFileDialog { Title = "Select Amerzone.exe", Filter = "Amerzone game executable (Amerzone.exe)|Amerzone.exe|Executable files (*.exe)|*.exe", CheckFileExists = true };
        if (File.Exists(gamePath.Text)) dialog.InitialDirectory = Path.GetDirectoryName(gamePath.Text);
        if (dialog.ShowDialog(this) == DialogResult.OK) SetGame(dialog.FileName, DescribeStore(dialog.FileName));
    }

    private void DetectGame()
    {
        var cached = Path.Combine(ModRoot, "GamePath.txt");
        if (File.Exists(cached))
        {
            var path = File.ReadAllText(cached).Trim();
            if (File.Exists(path)) { SetGame(path, DescribeStore(path)); return; }
        }
        var found = FindSteamGames().Concat(FindGogGames()).FirstOrDefault(File.Exists);
        if (found != null) SetGame(found, DescribeStore(found));
        else
        {
            gamePath.Clear();
            gameStatus.Text = "No copy detected. Browse to Amerzone.exe.";
            gameStatus.ForeColor = muted;
        }
    }

    private static IEnumerable<string> FindSteamGames()
    {
        var roots = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam");
            var root = key?.GetValue("SteamPath") as string;
            var exe = key?.GetValue("SteamExe") as string;
            if (!string.IsNullOrWhiteSpace(root)) roots.Add(root.Replace('/', '\\'));
            if (!string.IsNullOrWhiteSpace(exe)) roots.Add(Path.GetDirectoryName(exe)!);
        }
        catch { }
        foreach (var root in roots.ToArray())
        {
            var libraries = Path.Combine(root, "steamapps", "libraryfolders.vdf");
            if (!File.Exists(libraries)) continue;
            foreach (Match match in Regex.Matches(File.ReadAllText(libraries), @"(?m)^\s*""path""\s+""([^""]+)"""))
                roots.Add(match.Groups[1].Value.Replace("\\\\", "\\"));
        }
        foreach (var root in roots)
        {
            var apps = Path.Combine(root, "steamapps");
            var manifest = Path.Combine(apps, "appmanifest_2429190.acf");
            var installDir = "Amerzone Remake";
            if (File.Exists(manifest))
            {
                var match = Regex.Match(File.ReadAllText(manifest), @"""installdir""\s+""([^""]+)""");
                if (match.Success) installDir = match.Groups[1].Value;
            }
            var candidate = Path.Combine(apps, "common", installDir, "Amerzone.exe");
            if (File.Exists(candidate)) yield return candidate;
            foreach (var dir in new[] { "AmerzoneRemake", "Amerzone Remake" })
            {
                candidate = Path.Combine(apps, "common", dir, "Amerzone.exe");
                if (File.Exists(candidate)) yield return candidate;
            }
        }
    }

    private static IEnumerable<string> FindGogGames()
    {
        var candidates = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var root in new[] { Registry.LocalMachine, Registry.CurrentUser })
        foreach (var keyPath in new[] { @"SOFTWARE\GOG.com\Games", @"SOFTWARE\WOW6432Node\GOG.com\Games" })
        {
            try
            {
                using var games = root.OpenSubKey(keyPath);
                if (games == null) continue;
                foreach (var name in games.GetSubKeyNames())
                {
                    using var game = games.OpenSubKey(name);
                    var title = Convert.ToString(game?.GetValue("gameName")) ?? "";
                    if (!title.Contains("Amerzone", StringComparison.OrdinalIgnoreCase) && !name.Contains("Amerzone", StringComparison.OrdinalIgnoreCase)) continue;
                    foreach (var value in new[] { "path", "gamePath", "game" })
                    {
                        var path = Convert.ToString(game?.GetValue(value));
                        if (string.IsNullOrWhiteSpace(path)) continue;
                        candidates.Add(File.Exists(path) ? path : Path.Combine(path, "Amerzone.exe"));
                    }
                }
            }
            catch { }
        }
        foreach (var root in new[] { Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), @"C:\GOG Games", @"D:\GOG Games" }.Where(Directory.Exists))
        {
            foreach (var dir in new[] { "Amerzone - The Explorer's Legacy", "Amerzone - The Explorers Legacy", "AmerzoneRemake", "Amerzone Remake" })
                candidates.Add(Path.Combine(root, dir, "Amerzone.exe"));
            candidates.Add(Path.Combine(root, "GOG Galaxy", "Games", "Amerzone - The Explorer's Legacy", "Amerzone.exe"));
        }
        return candidates.Where(File.Exists);
    }

    private void SetGame(string path, string store)
    {
        gamePath.Text = Path.GetFullPath(path);
        gameStatus.Text = $"{store} copy found · Setup will verify its files before preparing VR.";
        gameStatus.ForeColor = Color.FromArgb(188, 208, 167);
        notice.Text = store.StartsWith("GOG", StringComparison.OrdinalIgnoreCase)
            ? "GOG is recognized by game-file signatures. Its installer path is included, but GOG VR launch cannot be runtime-tested here."
            : store.StartsWith("Steam", StringComparison.OrdinalIgnoreCase)
                ? "Steam is recognized by game-file signatures. Connect your headset and start your OpenXR runtime before launch."
                : "Setup verifies the selected game against known GOG and Steam file signatures before preparing VR.";
    }

    private static string DescribeStore(string path) => path.Contains("steamapps", StringComparison.OrdinalIgnoreCase) ? "Steam" : path.Contains("GOG", StringComparison.OrdinalIgnoreCase) ? "GOG" : "Amerzone";

    private void StartScript(string script)
    {
        if (activeProcess != null && !activeProcess.HasExited) return;
        var game = gamePath.Text.Trim().Trim('"');
        if (!File.Exists(game)) { MessageBox.Show(this, "Choose your Amerzone.exe first.", "Game not selected", MessageBoxButtons.OK, MessageBoxIcon.Information); return; }
        var scriptPath = Path.Combine(ModRoot, "scripts", script);
        if (!File.Exists(scriptPath)) { MessageBox.Show(this, $"The setup file is missing:\n{scriptPath}", "Mod files missing", MessageBoxButtons.OK, MessageBoxIcon.Error); return; }
        output.Clear();
        AppendLog(script == "Setup.ps1" ? "Preparing the mod and walking support…" : "Starting Amerzone through the selected store…");
        SetBusy(true);
        var start = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true, WorkingDirectory = ModRoot };
        start.ArgumentList.Add("-NoProfile");
        start.ArgumentList.Add("-ExecutionPolicy"); start.ArgumentList.Add("Bypass");
        start.ArgumentList.Add("-File"); start.ArgumentList.Add(scriptPath);
        start.ArgumentList.Add("-GamePath"); start.ArgumentList.Add(game);
        if (script == "Setup.ps1") start.ArgumentList.Add("-PassThru");
        activeProcess = new Process { StartInfo = start, EnableRaisingEvents = true };
        activeProcess.OutputDataReceived += (_, e) => { if (e.Data != null) BeginInvoke(() => AppendLog(e.Data)); };
        activeProcess.ErrorDataReceived += (_, e) => { if (e.Data != null) BeginInvoke(() => AppendLog(e.Data)); };
        activeProcess.Exited += (_, _) => BeginInvoke(() =>
        {
            var code = activeProcess?.ExitCode ?? -1;
            AppendLog(code == 0 ? "Finished successfully." : $"Stopped with exit code {code}. See the log above for details.");
            gameStatus.Text = code == 0 ? "Ready for your expedition." : "Setup or launch needs attention. See the log.";
            gameStatus.ForeColor = code == 0 ? Color.FromArgb(188, 208, 167) : Color.FromArgb(231, 154, 127);
            SetBusy(false);
        });
        try
        {
            if (!activeProcess.Start()) throw new InvalidOperationException("Could not start PowerShell.");
            activeProcess.BeginOutputReadLine();
            activeProcess.BeginErrorReadLine();
        }
        catch (Exception ex)
        {
            AppendLog(ex.Message);
            SetBusy(false);
        }
    }

    private void SetBusy(bool busy)
    {
        setupButton.Enabled = !busy;
        launchButton.Enabled = !busy;
        browseButton.Enabled = !busy;
        detectButton.Enabled = !busy;
        setupButton.Text = busy ? "WORKING…" : "PREPARE INSTALLATION";
    }

    private void AppendLog(string line)
    {
        output.AppendText($"{DateTime.Now:HH:mm:ss}  {line}{Environment.NewLine}");
        output.SelectionStart = output.TextLength;
        output.ScrollToCaret();
    }

    private void CollectLogs()
    {
        var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        void AddFile(string path, string entry)
        {
            try { if (File.Exists(path)) files.TryAdd(Path.GetFullPath(path), entry); }
            catch { }
        }

        try
        {
            foreach (var path in Directory.EnumerateFiles(ModRoot, "*.log", SearchOption.TopDirectoryOnly))
                AddFile(path, Path.Combine("mod", Path.GetFileName(path)));
            foreach (var path in Directory.EnumerateFiles(ModRoot, "frame-trace-*.csv", SearchOption.TopDirectoryOnly)
                         .OrderByDescending(File.GetLastWriteTimeUtc).Take(5))
                AddFile(path, Path.Combine("mod", Path.GetFileName(path)));
        }
        catch { }

        var gameExe = gamePath.Text.Trim().Trim('"');
        if (File.Exists(gameExe))
        {
            var gameLog = Path.Combine(Path.GetDirectoryName(gameExe)!, "Amerzone_Data", "output_log.txt");
            AddFile(gameLog, Path.Combine("game", "output_log.txt"));
        }

        var localLow = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "AppData", "LocalLow");
        try
        {
            if (Directory.Exists(localLow))
            foreach (var company in Directory.EnumerateDirectories(localLow))
            foreach (var product in Directory.EnumerateDirectories(company))
            {
                var companyName = Path.GetFileName(company);
                var productName = Path.GetFileName(product);
                if (!companyName.Contains("microids", StringComparison.OrdinalIgnoreCase) ||
                    !productName.Contains("amerzone", StringComparison.OrdinalIgnoreCase)) continue;
                AddFile(Path.Combine(product, "Player.log"), Path.Combine("game", "Player.log"));
            }
        }
        catch { }

        if (files.Count == 0)
        {
            MessageBox.Show(this, "No mod or game log files were found yet. Run the game first, then collect logs.", "No logs found", MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }

        try
        {
            var destination = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            if (string.IsNullOrWhiteSpace(destination)) destination = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
            Directory.CreateDirectory(destination);
            var archivePath = Path.Combine(destination, $"AmerzoneVR-logs-{DateTime.Now:yyyyMMdd-HHmmss-fff}.zip");
            using (var archive = ZipFile.Open(archivePath, ZipArchiveMode.Create))
                foreach (var entry in files)
                    archive.CreateEntryFromFile(entry.Key, entry.Value, CompressionLevel.Optimal);

            AppendLog($"Collected {files.Count} log files: {archivePath}");
            try
            {
                Process.Start(new ProcessStartInfo("explorer.exe", $"/select,\"{archivePath}\"") { UseShellExecute = true });
            }
            catch { }
            MessageBox.Show(this, $"Collected {files.Count} log files. The ZIP is on your Desktop:\n{archivePath}", "Logs collected", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
        catch (Exception ex)
        {
            AppendLog($"Log collection failed: {ex.Message}");
            MessageBox.Show(this, ex.Message, "Could not collect logs", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    private void Uninstall()
    {
        var expectedFiles = new[] { "AmerzoneVR.dll", "AmerzoneVRLauncher.exe", "AmerzoneVRControl.exe" };
        if (!expectedFiles.All(name => File.Exists(Path.Combine(ModRoot, name))))
        {
            MessageBox.Show(this, "The mod folder could not be verified. Run this launcher from the extracted AmerzoneVR folder.", "Uninstall unavailable", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }

        var answer = MessageBox.Show(this,
            $"Move this extracted mod folder to the Recycle Bin?\n\n{ModRoot}\n\nThis removes the mod, its settings, generated walking data, and collected logs in this folder. The game installation and saves are left alone.",
            "Uninstall Amerzone VR", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2);
        if (answer != DialogResult.Yes) return;

        var helper = Path.Combine(Path.GetTempPath(), $"AmerzoneVR-uninstall-{Guid.NewGuid():N}.ps1");
        const string script = "param([int]$ProcessId,[string]$Target)\n$ErrorActionPreference='Stop'\ntry { Wait-Process -Id $ProcessId -ErrorAction SilentlyContinue; Start-Sleep -Milliseconds 500; Add-Type -AssemblyName Microsoft.VisualBasic; [Microsoft.VisualBasic.FileIO.FileSystem]::DeleteDirectory($Target,[Microsoft.VisualBasic.FileIO.UIOption]::OnlyErrorDialogs,[Microsoft.VisualBasic.FileIO.RecycleOption]::SendToRecycleBin) } finally { Remove-Item -LiteralPath $PSCommandPath -Force -ErrorAction SilentlyContinue }\n";
        try
        {
            File.WriteAllText(helper, script);
            var start = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = Path.GetTempPath() };
            start.ArgumentList.Add("-NoProfile");
            start.ArgumentList.Add("-ExecutionPolicy"); start.ArgumentList.Add("Bypass");
            start.ArgumentList.Add("-File"); start.ArgumentList.Add(helper);
            start.ArgumentList.Add(Environment.ProcessId.ToString());
            start.ArgumentList.Add(ModRoot);
            Process.Start(start);
            MessageBox.Show(this, "The launcher will close, then the extracted mod folder will be moved to the Recycle Bin.", "Uninstall scheduled", MessageBoxButtons.OK, MessageBoxIcon.Information);
            Application.Exit();
        }
        catch (Exception ex)
        {
            try { File.Delete(helper); } catch { }
            MessageBox.Show(this, ex.Message, "Could not start uninstall", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }
}
