using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;

namespace UDaw.Updates
{
    internal sealed class Installation
    {
        internal const string Receipt = ".udaw-release.json";
        internal readonly string App, Backup, Updates;
        readonly RSA key;
        readonly string root;

        internal Installation(string directory, RSA verificationKey)
        {
            root = Path.GetFullPath(directory);
            App = Path.Combine(root, "App");
            Backup = Path.Combine(root, "Backup");
            Updates = Path.Combine(root, "Updates");
            key = verificationKey;
            EnsureDirectory(root);
            EnsureDirectory(Updates);
        }

        internal static void NoRedirect(string path)
        {
            Manifest.Require((File.GetAttributes(path) & FileAttributes.ReparsePoint) == 0,
                             "The update directory contains a link. No changes were made.");
        }

        static void EnsureDirectory(string name)
        {
            Directory.CreateDirectory(name);
            NoRedirect(name);
        }

        internal string Temporary(string label)
        {
            return Path.Combine(Updates, label + "-" + (label == "worker" ? Guid.NewGuid().ToString("N") : Path.GetRandomFileName()));
        }

        // Only signed, unmodified installations managed by this helper can be
        // moved or retired. Portable folders are read-only sources for reuse.
        internal Manifest Inspect(string directory)
        {
            NoRedirect(directory);
            string receipt = Path.Combine(directory, Receipt);
            NoRedirect(receipt);
            Manifest.Require(new FileInfo(receipt).Length <= Manifest.FeedLimit, "Invalid installation receipt.");
            var release = Manifest.Verify(File.ReadAllBytes(receipt), key, null);
            var remaining = new HashSet<string>(release.Index.Keys, StringComparer.Ordinal);
            var folders = new HashSet<string>(StringComparer.Ordinal);
            foreach (var path in release.Index.Keys)
                for (var i = path.IndexOf('/'); i >= 0; i = path.IndexOf('/', i + 1))
                    folders.Add(path.Substring(0, i));
            var stack = new Stack<string>();
            stack.Push(directory);
            while (stack.Count != 0)
            {
                foreach (var item in Directory.EnumerateFileSystemEntries(stack.Pop()))
                {
                    NoRedirect(item);
                    string name = item.Substring(directory.Length + 1).Replace('\\', '/');
                    if (Directory.Exists(item))
                    {
                        Manifest.Require(folders.Contains(name), "An extra folder was found in the managed installation.");
                        stack.Push(item);
                    }
                    else if (name != Receipt)
                    {
                        Manifest.Require(remaining.Remove(name) && release.Index[name].Matches(directory),
                                         "An installed file was changed or added. Preserve your files before updating.");
                    }
                }
            }
            Manifest.Require(remaining.Count == 0, "The installed copy is incomplete.");
            return release;
        }

        internal string Stage(byte[] envelope, string channel, string source, Action<string, Component, Stream> download)
        {
            var release = Manifest.Verify(envelope, key, channel);
            var stage = Temporary("stage");
            EnsureDirectory(stage);
            try
            {
                Delivery.Assemble(release, source, stage, download);
                File.WriteAllBytes(Path.Combine(stage, Receipt), envelope);
                return stage;
            }
            catch
            {
                RemoveTemporary(stage);
                throw;
            }
        }

        // Never recursively delete an application directory. Only disposable
        // work folders created by this transaction may be removed.
        internal void RemoveTemporary(string path)
        {
            if (Path.GetDirectoryName(Path.GetFullPath(path)) != Updates || !Directory.Exists(path)) return;
            try
            {
                NoRedirect(path);
                RemoveFiles(path);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        static void RemoveFiles(string directory)
        {
            foreach (string child in Directory.GetFileSystemEntries(directory))
            {
                NoRedirect(child);
                if (Directory.Exists(child)) RemoveFiles(child);
                else File.Delete(child);
            }
            Directory.Delete(directory);
        }

        internal void Activate(string candidate, bool rollback)
        {
            NoRedirect(root);
            NoRedirect(Updates);
            Manifest.Require(rollback ? candidate == Backup :
                Path.GetDirectoryName(candidate) == Updates && Path.GetFileName(candidate).StartsWith("stage-"),
                "Unexpected update location.");
            var next = Inspect(candidate);
            var current = Directory.Exists(App) ? Inspect(App) : null;
            if (!rollback && current != null)
                Manifest.Require(Version.Parse(next.version) > Version.Parse(current.version), "Outdated update.");
            string retired = null;
            if (!rollback && Directory.Exists(Backup))
            {
                Inspect(Backup);
                retired = Temporary("retired");
                Directory.Move(Backup, retired);
            }
            // Each rename is on the same volume. Keep the old tree intact
            // until its replacement has been verified and put in place.
            string old = rollback ? Temporary("swap") : Backup;
            bool moved = false;
            try
            {
                if (current != null)
                {
                    Directory.Move(App, old);
                    moved = true;
                }
                Directory.Move(candidate, App);
                if (rollback && moved) Directory.Move(old, Backup);
            }
            catch
            {
                if (moved && !Directory.Exists(App)) Directory.Move(old, App);
                if (retired != null && !Directory.Exists(Backup)) Directory.Move(retired, Backup);
                throw;
            }
            if (retired != null) RemoveTemporary(retired);
        }
    }
}
