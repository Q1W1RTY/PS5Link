// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
using System.Xml.Linq;
using PS5Link.Launcher;

var temp = Directory.CreateTempSubdirectory("ps5link-steam-");
try
{
    var library = Path.Combine(temp.FullName, "Steam Library");
    string[] paths = ["\"path\"\t\"" + library.Replace(@"\", @"\\") + "\""];
    Check(!LosslessScaling.HasInstallation(temp.FullName, paths));
    var apps = Path.Combine(library, "steamapps");
    var folder = Directory.CreateDirectory(Path.Combine(apps, "common", "Lossless Scaling"));
    File.WriteAllText(Path.Combine(apps, "appmanifest_993090.acf"), "");
    Check(!LosslessScaling.HasInstallation(temp.FullName, paths));
    File.WriteAllText(Path.Combine(folder.FullName, "LosslessScaling.exe"), "");
    Check(LosslessScaling.HasInstallation(temp.FullName, paths));
    Check(LosslessScaling.HasInstallation(library, []));
    Check(!LosslessScaling.HasInstallation(temp.FullName, []));
}
finally { temp.Delete(true); }
Console.WriteLine($"Local Steam installation detected: {LosslessScaling.Installed()}");

const string sample = """
    <Settings><GameProfiles>
      <Profile><Title>Default</Title><AutoScale>false</AutoScale></Profile>
      <Profile><Title>PS5Link</Title><Path>PS5Link.exe</Path><AutoScale>false</AutoScale>
        <FrameGeneration>LSFG4</FrameGeneration><LSFG3Mode1>ADAPTIVE</LSFG3Mode1>
        <LSFG3Multiplier>2</LSFG3Multiplier><CaptureApi>DXGI</CaptureApi>
        <QueueTarget>2</QueueTarget><Unknown>keep</Unknown>
      </Profile>
    </GameProfiles></Settings>
    """;
static void Check(bool condition)
{
    if (!condition) throw new Exception("LSFG check failed");
}
foreach (int index in new[] { -1, 0, 1, 2, 3, 9 })
    Check(LosslessScaling.FromIndex(index) == null);
for (int index = 4; index <= 8; index++)
{
    var preset = LosslessScaling.FromIndex(index)!;
    Check(preset.Fps == (index < 7 ? 30 : 60));
    Check(preset.Multiplier == (index - 4) % 3 + 2);
    var doc = XDocument.Parse(sample);
    var defaults = doc.Descendants("Profile").First().ToString();
    Check(LosslessScaling.Configure(doc, preset));
    Check(!LosslessScaling.Configure(doc, preset));
    var p = doc.Descendants("Profile").Last();
    Check((int)p.Element("LSFG3Multiplier")! == preset.Multiplier);
    Check((string?)p.Element("LSFG3Mode1") == "FIXED" && (bool)p.Element("AutoScale")!);
    Check((string?)p.Element("CaptureApi") == "WGC" && (int)p.Element("QueueTarget")! == 0);
    Check(LosslessScaling.Configure(doc, null) && !(bool)p.Element("AutoScale")!);
    Check((string?)p.Element("Unknown") == "keep" && doc.Descendants("Profile").First().ToString() == defaults);
    Console.WriteLine(preset.Caption);
}
foreach (string field in new[] { "LSFG4", "PS5Link.exe", "LSFG3Multiplier", "LSFG3Mode1" })
{
    var doc = XDocument.Parse(sample.Replace(field, "Unknown"));
    try { LosslessScaling.Configure(doc, LosslessScaling.Presets[0]); }
    catch (InvalidDataException) { continue; }
    throw new Exception($"Accepted invalid field {field}");
}
