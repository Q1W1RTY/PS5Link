// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
using System.Diagnostics;
using System.Xml.Linq;

namespace PS5Link.Launcher;

internal sealed record LosslessScaling(int Fps, int Multiplier)
{
    // Indices 0..3 are the existing native generators.
    internal static readonly LosslessScaling[] Presets =
        [new(30, 2), new(30, 3), new(30, 4), new(60, 2), new(60, 3)];
    internal static LosslessScaling? FromIndex(int index) => Presets.ElementAtOrDefault(index - 4);
    internal string Caption => $"LSFG 4 ×{Multiplier} · {Fps} → {Fps * Multiplier}";

    private static readonly string SettingsPath = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Lossless Scaling", "Settings.xml");
    internal static bool Initialized => File.Exists(SettingsPath);
    private const string ProfileName = "PS5Link";

    internal static bool Installed()
    {
        if (!OperatingSystem.IsWindows())
            return false;
        try
        {
            string? steam = Microsoft.Win32.Registry.GetValue(
                @"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) as string;
            steam ??= Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), "Steam");
            string libraries = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
            return HasInstallation(steam, File.Exists(libraries) ? File.ReadLines(libraries) : []);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Security.SecurityException)
        {
            return false;
        }
    }

    internal static bool HasInstallation(string steam, IEnumerable<string> libraries)
    {
        static bool Exists(string root) => Path.IsPathFullyQualified(root)
            && File.Exists(Path.Combine(root, "steamapps", "appmanifest_993090.acf"))
            && File.Exists(Path.Combine(root, "steamapps", "common", "Lossless Scaling", "LosslessScaling.exe"));
        if (Exists(steam))
            return true;
        foreach (var line in libraries)
        {
            var fields = line.Split('"');
            if (fields.Length >= 5 && fields[1] == "path" && Exists(fields[3].Replace(@"\\", @"\")))
                return true;
        }
        return false;
    }

    internal static void OpenSteam()
    {
        if (!Installed())
            throw new FileNotFoundException("LosslessScaling.exe");
        Process.Start(new ProcessStartInfo("steam://rungameid/993090") { UseShellExecute = true })?.Dispose();
    }

    // Only manage a dedicated profile bound to the stream executable. Never edit Default.
    internal static bool Configure(XDocument document, LosslessScaling? preset)
    {
        var profiles = document.Element("Settings")?.Element("GameProfiles")?.Elements("Profile")
            .Where(p => (string?)p.Element("Title") == ProfileName).ToArray() ?? [];
        if (profiles.Length == 0 && preset is null)
            return false;
        if (profiles.Length != 1 || !profiles[0].Descendants().Any(e => !e.HasElements &&
            string.Equals(Path.GetFileName(e.Value.Trim()), "PS5Link.exe", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("PS5Link.exe");

        var profile = profiles[0];
        bool changed = false;
        void Set(string key, string value)
        {
            var field = profile.Element(key) ?? throw new InvalidDataException(key);
            if (field.Value == value)
                return;
            field.Value = value;
            changed = true;
        }

        Set("AutoScale", preset is null ? "false" : "true");
        if (preset is null)
            return changed;

        // Use the enum values serialized by the installed version, never guess a new XML format.
        if ((string?)profile.Element("FrameGeneration") is not ("LSFG4" or "LSFG4_0"))
            throw new InvalidDataException("LSFG 4");
        var multiplier = new[] { "LSFG4Multiplier", "LSFG3Multiplier", "LSFGMultiplier" }
            .FirstOrDefault(name => profile.Element(name) != null) ?? throw new InvalidDataException("Multiplier");
        var mode = new[] { "LSFG4Mode1", "LSFG4Mode", "LSFG3Mode1", "LSFGMode" }
            .FirstOrDefault(name => profile.Element(name)?.Value.ToUpperInvariant() is "FIXED" or "ADAPTIVE");
        if (mode == null)
            throw new InvalidDataException("Fixed");
        Set(mode, profile.Element(mode)!.Value is "Adaptive" or "Fixed" ? "Fixed" : "FIXED");
        Set(multiplier, preset.Multiplier.ToString(System.Globalization.CultureInfo.InvariantCulture));
        Set("CaptureApi", "WGC");
        foreach (var key in new[] { "QueueTarget", "CaptureQueueTarget" })
            if (profile.Element(key) != null)
                Set(key, "0");
        return changed;
    }

    internal static async Task PrepareAsync(LosslessScaling? preset, CancellationToken token)
    {
        string marker = SettingsPath + ".ps5link.active";
        if (preset == null && (!File.Exists(marker) || !Installed()))
            return;
        if (preset != null && !Installed())
            throw new FileNotFoundException("LosslessScaling.exe");
        if (!Initialized)
        {
            if (preset != null)
                throw new InvalidDataException("Settings.xml");
            return;
        }
        var original = File.ReadAllBytes(SettingsPath);
        var document = XDocument.Load(new MemoryStream(original), LoadOptions.PreserveWhitespace);
        bool changed = Configure(document, preset);
        bool running = Running();
        if (running && changed)
            throw new InvalidOperationException("Lossless Scaling");
        if (preset != null && !File.Exists(marker))
            File.WriteAllText(marker, ProfileName);
        if (changed)
        {
            string temp = SettingsPath + $".{Guid.NewGuid():N}.tmp";
            try
            {
                document.Save(temp, SaveOptions.DisableFormatting);
                if (!File.ReadAllBytes(SettingsPath).SequenceEqual(original) || Running())
                    throw new InvalidOperationException("Lossless Scaling");
                File.Replace(temp, SettingsPath, SettingsPath + ".ps5link.bak");
            }
            finally { File.Delete(temp); }
        }
        if (preset == null)
        {
            File.Delete(marker);
            return;
        }
        if (running)
            return;
        OpenSteam();
        for (int attempt = 0; attempt < 60; attempt++)
        {
            await Task.Delay(250, token);
            if (Running())
                return;
        }
        throw new TimeoutException();
    }

    private static bool Running()
    {
        var processes = Process.GetProcessesByName("LosslessScaling");
        foreach (var process in processes)
            process.Dispose();
        return processes.Length > 0;
    }
}
