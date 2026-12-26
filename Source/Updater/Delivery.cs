using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Net;

namespace UDaw.Updates
{
    internal static class Delivery
    {
        const string Repository = "vfalendysh/uDAW-releases";
        internal static byte[] ReadFeed(string channel)
        {
            using (var stream = new MemoryStream())
            {
                Fetch("https://raw.githubusercontent.com/" + Repository + "/main/" + channel + ".json",
                      stream, Manifest.FeedLimit);
                return stream.ToArray();
            }
        }

        internal static void Download(string version, Component c, Stream output)
        {
            Fetch("https://github.com/" + Repository + "/releases/download/v" + version + "/" + c.file, output, c.size);
        }

        static void Fetch(string address, Stream output, long limit)
        {
            // Framework csc can otherwise inherit obsolete TLS defaults.
            ServicePointManager.SecurityProtocol = SecurityProtocolType.SystemDefault;
            ServicePointManager.CheckCertificateRevocationList = true;
            var uri = new Uri(address);
            var timer = System.Diagnostics.Stopwatch.StartNew();
            for (var n = 0; n < 4; ++n)
            {
                Manifest.Require(uri.Scheme == "https" && uri.IsDefaultPort && uri.UserInfo == "" &&
                    (uri.Host == "github.com" || uri.Host == "raw.githubusercontent.com" ||
                     uri.Host == "release-assets.githubusercontent.com" || uri.Host == "objects.githubusercontent.com"),
                    "Unexpected update server.");
                var request = (HttpWebRequest)WebRequest.Create(uri);
                request.AllowAutoRedirect = false;
                request.UserAgent = "uDAW-Windows-Updater/1";
                request.Timeout = request.ReadWriteTimeout = 30000;
                using (var response = (HttpWebResponse)request.GetResponse())
                {
                    if ((int)response.StatusCode >= 300 && (int)response.StatusCode <= 399)
                    {
                        uri = new Uri(uri, response.Headers["Location"]);
                        continue;
                    }
                    Manifest.Require(response.StatusCode == HttpStatusCode.OK && response.ContentLength <= limit,
                                     "Unexpected download response.");
                    using (var input = response.GetResponseStream())
                        Copy(input, output, limit, timer);
                    return;
                }
            }
            throw new InvalidDataException("Too many redirects.");
        }

        static void Copy(Stream input, Stream output, long remaining, System.Diagnostics.Stopwatch timer)
        {
            var buffer = new byte[65536];
            int count;
            while ((count = input.Read(buffer, 0, buffer.Length)) > 0)
            {
                remaining -= count;
                Manifest.Require(remaining >= 0 && timer.Elapsed.TotalMinutes < 10, "Download exceeded its limits.");
                output.Write(buffer, 0, count);
            }
        }

        // Always assemble a complete new tree. Never extract into a running
        // installation, or derive a destination from an unchecked ZIP member.
        internal static void Assemble(Manifest release, string source, string target,
                                      Action<string, Component, Stream> download)
        {
            foreach (var c in release.components)
            {
                if (!c.NeedsDownload(source))
                {
                    foreach (var entry in c.files)
                    {
                        var file = Destination(target, entry);
                        if (entry.metadata == null) File.Copy(Path.Combine(source, entry.path), file);
                        else File.WriteAllBytes(file, Convert.FromBase64String(entry.metadata));
                    }
                    continue;
                }
                var temporary = Path.Combine(target, Path.GetRandomFileName());
                using (var output = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write))
                    download(release.version, c, output);
                Manifest.Require(new FileInfo(temporary).Length == c.size && Entry.Hash(temporary) == c.sha256,
                                 "Corrupt component download.");
                Extract(temporary, target, c);
                File.Delete(temporary);
            }
            foreach (var entry in release.Index.Values)
                Manifest.Require(entry.Matches(target), "File verification failed.");
            Manifest.Require(File.ReadAllText(Path.Combine(target, "BUILD-COMMIT.txt")).Trim() == release.commit,
                             "Different source revision.");
        }

        static string Destination(string root, Entry file)
        {
            string name = Path.Combine(root, file.path);
            Directory.CreateDirectory(Path.GetDirectoryName(name));
            return name;
        }

        static void Extract(string archive, string target, Component c)
        {
            var expected = new Dictionary<string, Entry>(StringComparer.Ordinal);
            foreach (var entry in c.files) expected.Add(entry.path, entry);
            using (var zip = ZipFile.OpenRead(archive))
            {
                var timer = System.Diagnostics.Stopwatch.StartNew();
                foreach (var item in zip.Entries)
                {
                    Entry file;
                    Manifest.Require(expected.TryGetValue(item.FullName, out file) && item.Length == file.size,
                                     "Unexpected file in update archive.");
                    expected.Remove(item.FullName);
                    using (var input = item.Open())
                    using (var output = new FileStream(Destination(target, file), FileMode.CreateNew, FileAccess.Write))
                        Copy(input, output, file.size, timer);
                }
            }
            Manifest.Require(expected.Count == 0, "Missing file in update archive.");
        }
    }
}
