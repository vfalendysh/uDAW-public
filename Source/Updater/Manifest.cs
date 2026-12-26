using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

namespace UDaw.Updates
{
    internal sealed class Envelope
    {
        public string payload { get; set; }
        public string signature { get; set; }
    }

    internal sealed class Entry
    {
        public string path { get; set; }
        public string metadata { get; set; }
        public string sha256 { get; set; }
        public long size { get; set; }

        public bool Matches(string root)
        {
            var name = Path.Combine(root, path);
            return File.Exists(name) && new FileInfo(name).Length == size && Hash(name) == sha256;
        }

        public static string Hash(string path)
        {
            using (var file = File.OpenRead(path))
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(file)).Replace("-", "").ToLowerInvariant();
        }

        public static string Digest(string value)
        {
            Manifest.Require(value != null && Regex.IsMatch(value, @"\A[a-fA-F0-9]{64}\z"), "Missing file hash.");
            return value.ToLowerInvariant();
        }
    }

    internal sealed class Component
    {
        public string id { get; set; }
        public string version { get; set; }
        public string file { get; set; }
        public long size { get; set; }
        public string sha256 { get; set; }
        public Entry[] files { get; set; }
        internal bool NeedsDownload(string source)
        {
            return !Array.TrueForAll(files, entry => entry.metadata != null || entry.Matches(source));
        }
    }

    internal sealed class Manifest
    {
        public int schema { get; set; }
        public string channel { get; set; }
        public string version { get; set; }
        public string commit { get; set; }
        public Component[] components { get; set; }

        internal const int FeedLimit = 1024 * 1024;
        internal readonly Dictionary<string, Entry> Index = new Dictionary<string, Entry>(StringComparer.OrdinalIgnoreCase);
        internal static void Require(bool valid, string error)
        {
            if (!valid) throw new InvalidDataException(error);
        }

        // The key comes only from the compiled updater. Neither a download nor
        // a command-line option can choose a different trust root.
        internal static Manifest Verify(byte[] envelope, RSA key, string expectedChannel)
        {
            Require(envelope.Length <= FeedLimit && key.KeySize >= 3072, "Invalid update metadata.");
            var utf8 = new UTF8Encoding(false, true);
            var json = new JavaScriptSerializer { MaxJsonLength = FeedLimit, RecursionLimit = 12 };
            var message = json.Deserialize<Envelope>(utf8.GetString(envelope));
            var bytes = Convert.FromBase64String(message.payload);
            Require(key.VerifyData(bytes, Convert.FromBase64String(message.signature),
                                   HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1),
                    "The update signature is invalid.");
            var release = json.Deserialize<Manifest>(utf8.GetString(bytes));
            release.Validate(expectedChannel);
            return release;
        }

        internal static void CheckPath(string path)
        {
            Require(!string.IsNullOrEmpty(path) && path.Length <= 190 &&
                    Regex.IsMatch(path, @"\A[A-Za-z0-9_. ()/-]+\z"), "Invalid update path.");
            foreach (var part in path.Split('/'))
                Require(part.Length != 0 && part.Trim(' ') == part && !part.EndsWith(".") &&
                        !Regex.IsMatch(part, @"(?i)^(con|prn|aux|nul|com\d|lpt\d)(\.|$)"), "Unsafe update path.");
        }

        void Validate(string expectedChannel)
        {
            Require(schema == 1 && (channel == "stable" || channel == "beta") &&
                    (expectedChannel == null || channel == expectedChannel), "Unexpected update channel or format.");
            Require(Regex.IsMatch(version, @"\A\d{1,5}\.\d{1,5}\.\d{1,5}\z", RegexOptions.ECMAScript) &&
                    Version.Parse(version).ToString() == version &&
                    Regex.IsMatch(commit, @"\A[0-9a-f]{40}\z"), "Invalid release identity.");
            var archives = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var ids = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            long expanded = 0, compressed = 0;
            Require(components.Length > 0 && components.Length <= 256, "Invalid component count.");
            foreach (var c in components)
            {
                bool core = c.id == "core";
                CheckPath(c.id);
                Require(ids.Add(c.id) && c.id.IndexOf('/') < 0 &&
                        (core ? c.version == version : c.id.EndsWith(".vst3", StringComparison.Ordinal)),
                        "Invalid component identity.");
                Require(archives.Add(c.file) && Regex.IsMatch(c.file, @"\A[A-Za-z0-9_-][A-Za-z0-9_.-]*\.zip\z") &&
                        c.size > 0 && c.size <= 512 * 1024 * 1024 && c.files.Length > 0, "Invalid component archive.");
                compressed += c.size;
                c.sha256 = Entry.Digest(c.sha256);
                foreach (var item in c.files)
                {
                    CheckPath(item.path);
                    bool plugin = item.path.StartsWith("Plugins/", StringComparison.OrdinalIgnoreCase);
                    Require((core ? !plugin : item.path.StartsWith("Plugins/Inserts/" + c.id + "/Contents/", StringComparison.Ordinal)) &&
                            !item.path.Equals(Installation.Receipt, StringComparison.OrdinalIgnoreCase) &&
                            item.size >= 0 && item.size <= 512 * 1024 * 1024, "Unexpected component file.");
                    if (item.metadata != null)
                        Require((item.path == "BUILD-COMMIT.txt" || item.path == "BUILD-INVENTORY.txt") &&
                                Convert.FromBase64String(item.metadata).Length == item.size, "Unexpected embedded data.");
                    Index.Add(item.path, item);
                    item.sha256 = Entry.Digest(item.sha256);
                    expanded += item.size;
                }
                if (!core) Require(Index.ContainsKey("Plugins/Inserts/" + c.id + "/Contents/x86_64-win/" + c.id),
                                   "Missing plug-in module.");
            }
            Require(compressed <= 1024L * 1024 * 1024 && expanded <= 2L * 1024 * 1024 * 1024, "Release too large.");
            foreach (var path in new[] { "uDAW.exe", "uDAWUpdate.exe", "BUILD-COMMIT.txt", "BUILD-INVENTORY.txt", "LICENSE" })
                Require(Index.ContainsKey(path), "Missing " + path);
        }
    }
}
