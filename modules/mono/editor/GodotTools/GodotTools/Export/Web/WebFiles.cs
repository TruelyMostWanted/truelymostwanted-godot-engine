using System;
using System.IO;
using System.IO.Compression;
using System.Threading;

namespace GodotTools.Export.Web
{
    internal static class WebFiles
    {
        public static void DeleteFolder(string folder)
        {
            if (Directory.Exists(folder))
                Directory.Delete(folder, recursive: true);
        }

        /// <summary>Deletes what a canceled or failed step left. A file that is still open is only a warning.</summary>
        public static void TryDeleteFolder(string folder)
        {
            try
            {
                DeleteFolder(folder);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                Godot.GD.PushWarning($"Could not delete {folder}: {e.Message}");
            }
        }

        public static void TryDeleteFile(string path)
        {
            try
            {
                File.Delete(path);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                Godot.GD.PushWarning($"Could not delete {path}: {e.Message}");
            }
        }

        /// <summary>Gives a finished folder its name. A virus scanner may still read the new files for a moment.</summary>
        public static void MoveFolder(string from, string to)
        {
            for (int tries = 0; ; tries++)
            {
                try
                {
                    Directory.Move(from, to);
                    return;
                }
                catch (Exception e) when (tries < 20 && e is (IOException or UnauthorizedAccessException))
                {
                    Thread.Sleep(500);
                }
            }
        }

        public static void Unpack(string archivePath, string folder, WebProgress progress)
        {
            string root = Path.GetFullPath(folder) + Path.DirectorySeparatorChar;
            using ZipArchive archive = ZipFile.OpenRead(archivePath);
            foreach (ZipArchiveEntry entry in archive.Entries)
            {
                string path = Path.GetFullPath(Path.Combine(root, entry.FullName));
                if (!path.StartsWith(root, StringComparison.Ordinal))
                    throw new InvalidDataException($"{archivePath} holds a file outside of its folder: {entry.FullName}");
                if (entry.FullName.EndsWith('/'))
                    continue;
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                entry.ExtractToFile(path, overwrite: true);
                progress.Update();
            }
        }
    }
}
