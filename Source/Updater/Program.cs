using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Web.Script.Serialization;
using System.IO;
using System.Net;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

namespace UDaw.Updates
{
    internal sealed class Preferences
    {
        internal string Mode = "manual", Channel = "stable";
        internal static Preferences Read(string directory)
        {
            var p = new Preferences();
            string file = Path.Combine(directory, "preferences.txt");
            if (!File.Exists(file)) return p;
            Installation.NoRedirect(file);
            var lines = File.ReadAllLines(file);
            if (lines.Length >= 2 && (lines[0].Trim() == "automatic" || lines[0].Trim() == "notify")) p.Mode = "notify";
            if (lines.Length >= 2 && lines[1].Trim() == "beta") p.Channel = "beta";
            return p;
        }
    }

    internal static class Program
    {
        static Dictionary<string, string> messages;

        internal static void SelectLanguage(string directory, string code)
        {
            messages = null;
            if (String.IsNullOrEmpty(code) || code.Length > 32 ||
                !System.Text.RegularExpressions.Regex.IsMatch(code, @"\A[A-Za-z0-9_-]+\z")) return;
            // Prefer the exact pack, then a regional fallback as in UiLanguage.cpp.
            for (;;)
            {
                if (code.Equals("en", StringComparison.OrdinalIgnoreCase)) return;
                string path = Path.Combine(directory, code + ".json");
                if (File.Exists(path))
                {
                    try
                    {
                        messages = new JavaScriptSerializer().Deserialize<Dictionary<string, string>>(File.ReadAllText(path));
                        if (messages != null) return;
                    }
                    catch (Exception) { /* A damaged optional catalog must not prevent the check. */ }
                }
                string normalized = code.ToLowerInvariant().Replace('_', '-');
                if (normalized != code) { code = normalized; continue; }
                int split = code.LastIndexOf('-');
                if (split <= 0) return;
                code = code.Substring(0, split);
            }
        }

        internal static string Text(string english)
        {
            string result;
            return messages != null && messages.TryGetValue(english, out result) && !String.IsNullOrWhiteSpace(result)
                ? result : english;
        }

        internal static string Unconfigured(Version installed)
        {
            return Text("Installed version: {0}").Replace("{0}", installed.ToString()) +
                   "\n\n" + Text("Online version checks require a trusted release build.");
        }

        static void Notice(string message)
        {
            MessageBox.Show(message, "uDAW " + Text("Software Updates"), MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        internal static bool TryParseCheckArguments(string[] args, out int pid, out bool background)
        {
            pid = 0;
            background = false;
            if ((args.Length != 2 && args.Length != 3) || !Int32.TryParse(args[1], out pid) || pid <= 0) return false;
            switch (args[0])
            {
                case "--startup-version-check":
                case "--background":
                    background = true;
                    return true;
                case "--version-check":
                case "--check":
                    return true;
                default:
                    return false;
            }
        }

        internal static string DescribeVersions(Version installed, Manifest release, bool background)
        {
            string current = Text("Installed version: {0}").Replace("{0}", installed.ToString());
            bool beta = release.channel == "beta";
            if (Version.Parse(release.version) > installed)
                return current + "\n" + Text(beta ? "New beta version: {0}" : "New stable version: {0}").Replace("{0}", release.version) +
                       "\n\n" + Text("Visit the official uDAW release page to download and install it manually.");
            if (background) return null;
            return current + "\n" + Text(beta ? "Latest beta version: {0}" : "Latest stable version: {0}").Replace("{0}", release.version) +
                   "\n\n" + Text("No newer version is available.");
        }

        [STAThread]
        static int Main(string[] args)
        {
            int pid;
            bool background;
            if (!TryParseCheckArguments(args, out pid, out background)) return 2;
            try
            {
                Application.EnableVisualStyles();
                if (args.Length == 3) SelectLanguage(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "languages"), args[2]);
                string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
                Manifest.Require(Path.IsPathRooted(local), "Local application folder unavailable.");
                var preferences = Preferences.Read(Path.Combine(local, "uDAW", "Updates"));
                if (background && preferences.Mode == "manual") return 0;

                using (var host = Process.GetProcessById(pid))
                using (var reader = new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream("ReleaseKey.xml")))
                using (var key = new RSACng())
                {
                    var hostPath = host.MainModule.FileName;
                    Manifest.Require(Path.GetFileName(hostPath).Equals("uDAW.exe", StringComparison.OrdinalIgnoreCase),
                                     "Launch the version checker from uDAW.");
                    var installed = Version.Parse(FileVersionInfo.GetVersionInfo(hostPath).ProductVersion);
                    string xml = reader.ReadToEnd().Trim();
                    if (xml.Length == 0 || xml == "<Unconfigured/>")
                    {
                        if (!background)
                            Notice(Unconfigured(installed));
                        return 0;
                    }

                    key.FromXmlString(xml);
                    var release = Manifest.Verify(Delivery.ReadFeed(preferences.Channel), key, preferences.Channel);
                    string message = DescribeVersions(installed, release, background);
                    if (message != null && !host.HasExited) Notice(message);
                }
                return 0;
            }
            catch (Exception e)
            {
                if (!background)
                    Notice(Text(e is WebException
                        ? "The release feed is unavailable. Check your connection and try again later."
                        : "Could not verify the latest uDAW version."));
                return 1;
            }
        }
    }
}
