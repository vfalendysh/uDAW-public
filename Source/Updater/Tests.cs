using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

namespace UDaw.Updates
{
    internal static class Tests
    {
        static readonly string[] core = { "uDAW.exe", "uDAWUpdate.exe", "BUILD-COMMIT.txt", "BUILD-INVENTORY.txt", "LICENSE" };
        const string module = "Plugins/Inserts/uDAW Keys.vst3/Contents/x86_64-win/uDAW Keys.vst3";
        static string folder;
        static int downloads;

        static Component Make(string id, string file, string[] paths, string version)
        {
            var archive = Path.Combine(folder, file);
            if (File.Exists(archive)) File.Delete(archive);
            using (var zip = ZipFile.Open(archive, ZipArchiveMode.Create))
                foreach (var path in paths) zip.CreateEntryFromFile(Path.Combine(folder, path), path);
            return new Component {
                id = id, version = version, file = file, size = new FileInfo(archive).Length, sha256 = Entry.Hash(archive),
                files = paths.Select(p => new Entry { path = p, sha256 = Entry.Hash(Path.Combine(folder, p)),
                                                       size = new FileInfo(Path.Combine(folder, p)).Length }).ToArray()
            };
        }

        static byte[] Sign(Manifest release, RSA key)
        {
            var json = new JavaScriptSerializer();
            byte[] data = Encoding.UTF8.GetBytes(json.Serialize(release));
            var signature = key.SignData(data, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
            return Encoding.UTF8.GetBytes(json.Serialize(new Envelope {
                signature = Convert.ToBase64String(signature), payload = Convert.ToBase64String(data)
            }));
        }

        static void Download(string version, Component c, Stream output)
        {
            downloads++;
            using (var source = File.OpenRead(Path.Combine(folder, c.file))) source.CopyTo(output);
        }

        static void Reject(Action action)
        {
            try { action(); }
            catch (InvalidDataException) { return; }
            catch (IOException) { return; }
            throw new Exception("Expected a rejection.");
        }

        static void Expect(bool success)
        {
            if (!success) throw new Exception("Unexpected installation state.");
        }

        static void Check(RSA key)
        {
            var store = new Installation(Path.Combine(folder, "local"), key);
            Expect(Preferences.Read(store.Updates).Mode == "manual");
            File.WriteAllText(Path.Combine(store.Updates, "preferences.txt"), "notify\nbeta\n");
            Expect(Preferences.Read(store.Updates).Channel == "beta" && Preferences.Read(store.Updates).Mode == "notify");
            File.WriteAllText(Path.Combine(store.Updates, "preferences.txt"), "automatic\nbeta\n");
            Expect(Preferences.Read(store.Updates).Channel == "beta" && Preferences.Read(store.Updates).Mode == "notify");

            int pid;
            bool background;
            Expect(Program.TryParseCheckArguments(new[] { "--version-check", "1" }, out pid, out background) && pid == 1 && !background);
            Expect(Program.TryParseCheckArguments(new[] { "--startup-version-check", "1" }, out pid, out background) && background);
            Expect(Program.TryParseCheckArguments(new[] { "--check", "1" }, out pid, out background) && !background);
            Expect(Program.TryParseCheckArguments(new[] { "--background", "1" }, out pid, out background) && background);
            Expect(!Program.TryParseCheckArguments(new[] { "--rollback", "1" }, out pid, out background));
            Expect(Program.TryParseCheckArguments(new[] { "--version-check", "1", "uk" }, out pid, out background) && !background);
            Expect(!Program.TryParseCheckArguments(new[] { "--version-check", "0" }, out pid, out background));

            foreach (string path in core) File.WriteAllText(Path.Combine(folder, path), "old");
            Directory.CreateDirectory(Path.GetDirectoryName(Path.Combine(folder, module)));
            File.WriteAllText(Path.Combine(folder, module), "instrument");
            string commit = new string('c', 40);
            File.WriteAllText(Path.Combine(folder, "BUILD-COMMIT.txt"), commit);
            var release = new Manifest { schema = 1, channel = "stable", version = "1.0.0", commit = commit,
                components = new[] { Make("core", "core.zip", core, "1.0.0"),
                                     Make("uDAW Keys.vst3", "keys.zip", new[] { module }, "1.2.3") } };
            var initial = Sign(release, key);
            var verified = Manifest.Verify(initial, key, "stable");
            var current = new Version("1.0.0");
            var older = new Version("0.7.21");
            Expect(Program.DescribeVersions(current, verified, true) == null);
            Expect(Program.DescribeVersions(current, verified, false).Contains("Installed version: 1.0.0"));
            var notice = Program.DescribeVersions(older, verified, true);
            Expect(notice.Contains("Installed version: 0.7.21") && notice.Contains("New stable version: 1.0.0"));

            string empty = Path.Combine(folder, "empty");
            Reject(() => store.Stage(initial, "beta", empty, Download));
            using (var wrong = new RSACng(3072))
                Reject(() => Manifest.Verify(initial, wrong, "stable"));
            foreach (var path in new[] { "../escape", "C:/escape", "CON", "file:stream", "a//b", "a./b", "/root", "a\\b" })
            {
                release.components[0].files[0].path = path;
                Reject(() => store.Stage(Sign(release, key), "stable", empty, Download));
            }
            release.components[0].files[0].path = core[0];
            Expect(downloads == 0);
            Reject(() => store.Stage(initial, "stable", empty, (v, c, target) => target.WriteByte(1)));
            Expect(!Directory.Exists(store.App) && !Directory.GetDirectories(store.Updates).Any());
            store.Activate(store.Stage(initial, "stable", empty, Download), false);
            Expect(downloads == 2 && store.Inspect(store.App).version == "1.0.0");

            File.WriteAllText(Path.Combine(folder, core[0]), "new");
            release.version = "1.0.1";
            release.components[0] = Make("core", "core.zip", core, release.version);
            var update = Sign(release, key);
            var candidate = store.Stage(update, "stable", store.App, Download);
            Expect(downloads == 3);
            var personal = Path.Combine(store.App, "user.wav");
            File.WriteAllText(personal, "mine");
            Reject(() => store.Activate(candidate, false));
            Expect(File.ReadAllText(personal) == "mine");
            File.Delete(personal);
            // A lock acquired after staging must leave the installed copy intact.
            using (File.Open(Path.Combine(store.App, core[0]), FileMode.Open, FileAccess.Read, FileShare.None))
                Reject(() => store.Activate(candidate, false));
            Expect(store.Inspect(store.App).version == "1.0.0");
            store.Activate(candidate, false);
            Expect(store.Inspect(store.App).version == "1.0.1" && store.Inspect(store.Backup).version == "1.0.0");
            Reject(() => store.Activate(store.Backup, false));
            store.Activate(store.Backup, true);
            Expect(store.Inspect(store.App).version == "1.0.0" && store.Inspect(store.Backup).version == "1.0.1");
            // Only the instrument changed. New signed build metadata must not
            // trigger a core transfer even though the inventory has changed.
            release.version = "1.0.2";
            release.commit = new string('b', 40);
            File.WriteAllText(Path.Combine(folder, core[0]), "old");
            File.WriteAllText(Path.Combine(folder, core[2]), release.commit);
            File.WriteAllText(Path.Combine(folder, core[3]), "updated inventory");
            File.WriteAllText(Path.Combine(folder, module), "new instrument");
            release.components[0] = Make("core", "core.zip", core, release.version);
            foreach (int index in new[] {2, 3})
                release.components[0].files[index].metadata = Convert.ToBase64String(File.ReadAllBytes(Path.Combine(folder, core[index])));
            release.components[1] = Make("uDAW Keys.vst3", "keys.zip", new[] { module }, "1.2.4");
            File.Delete(Path.Combine(folder, "core.zip"));
            candidate = store.Stage(Sign(release, key), "stable", store.App, Download);
            Expect(downloads == 4 && store.Inspect(candidate).version == "1.0.2");
            store.RemoveTemporary(candidate);
            File.AppendAllText(Path.Combine(store.Backup, module), "corrupt");
            Reject(() => store.Activate(store.Backup, true));
            Expect(store.Inspect(store.App).version == "1.0.0");
        }

        // Exercise the real publisher's output offline, using only a public
        // test key. No path or key overrides exist in the production entry point.
        static void Feed(string[] args, RSA key)
        {
            key.FromXmlString(File.ReadAllText(args[0]));
            var data = File.ReadAllBytes(args[1]);
            var store = new Installation(Path.Combine(folder, "published"), key);
            var archiveRoot = Path.GetDirectoryName(args[1]);
            store.Activate(store.Stage(data, "stable", args[2], (version, c, output) => {
                downloads++;
                using (var source = File.OpenRead(Path.Combine(archiveRoot, c.file))) source.CopyTo(output);
            }), false);
            var installed = store.Inspect(store.App);
            Console.WriteLine("Publisher verified: {0}, {1} files, {2} components, {3} downloads",
                installed.version, installed.Index.Count, installed.components.Length, downloads);
        }

        static int Main(string[] args)
        {
            if (args.Length == 1)
            {
                foreach (var code in new[] { "fr", "es", "de", "it", "uk" })
                {
                    Program.SelectLanguage(args[0], code + "-region");
                    var installed = new Version("0.7.35");
                    Expect(!Program.Unconfigured(installed).Contains("Installed version") &&
                           !Program.Unconfigured(installed).Contains("trusted release") &&
                           Program.Unconfigured(installed).Contains("0.7.35"));
                    foreach (var channel in new[] { "stable", "beta" })
                    {
                        var entry = new Manifest { channel = channel, version = "1.0.0" };
                        var notice = Program.DescribeVersions(installed, entry, true);
                        Expect(notice.Contains("1.0.0") && !notice.Contains("New ") && !notice.Contains("Visit the official"));
                        entry.version = "0.7.35";
                        Expect(Program.DescribeVersions(installed, entry, true) == null);
                        var current = Program.DescribeVersions(installed, entry, false);
                        Expect(!current.Contains("Latest ") && !current.Contains("No newer"));
                    }
                }
                Program.SelectLanguage(args[0], "en");
            }
            folder = Path.Combine(Path.GetTempPath(), "ud" + Path.GetRandomFileName());
            Directory.CreateDirectory(folder);
            try
            {
                using (var key = new RSACng(3072))
                {
                    if (args.Length == 3) Feed(args, key);
                    else Check(key);
                }
                Console.WriteLine("Update tests passed.");
                return 0;
            }
            catch (Exception e) { Console.Error.WriteLine(e); return 1; }
            finally { Directory.Delete(folder, true); }
        }
    }
}
