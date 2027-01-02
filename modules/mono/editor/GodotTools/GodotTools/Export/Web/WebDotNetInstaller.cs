using System;
using System.Collections.Generic;
using System.Formats.Tar;
using System.IO;
using System.IO.Compression;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;
using Godot;
using GodotTools.Internals;
using OS = GodotTools.Utils.OS;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// Gets .NET 12 with its web tools into a folder of the editor. The .NET of the computer stays as it is.
    /// </summary>
    internal static class WebDotNetInstaller
    {
        /// <summary>Behind <c>--</c> in the command of an export without a window, for a build server.</summary>
        public const string CommandLineArgument = "--install-dotnet-web";

        private static bool _triedFromCommandLine;

        /// <summary>Asks first, because it is a big download. Calls <paramref name="finished"/> at the end.</summary>
        public static void InstallAfterQuestion(Action finished)
        {
            const string Title = ".NET for Web";
            var dialog = new ConfirmationDialog { Title = Title.TTR(), OkButtonText = "Install".TTR() };
            var lines = new VBoxContainer();
            dialog.AddChild(lines);
            lines.AddChild(new Label
            {
                Text = "Install .NET 12 with its web tools?".TTR(),
                ThemeTypeVariation = "HeaderSmall",
            });
            lines.AddChild(new Label
            {
                Text = ("The download has 321 MB and more, later it takes about 3 GB.\n" +
                        "It goes into a folder of the editor. Your installed .NET stays as it is.").TTR(),
            });
            var warning = new Label
            {
                Text = ".NET 12 is an alpha version. Its release is planned for November 2027.".TTR(),
            };
            warning.AddThemeColorOverride("font_color",
                EditorInterface.Singleton.GetEditorTheme().GetColor("warning_color", "Editor"));
            lines.AddChild(warning);

            dialog.Confirmed += () =>
            {
                string? error = Install();
                if (error != null)
                    GodotSharpEditor.Instance.ShowErrorDialog(error, Title.TTR());
                finished();
                // Not earlier: the installation draws frames, and a window that is freed in one of them still
                // sends its signal.
                dialog.QueueFree();
            };
            dialog.Canceled += dialog.QueueFree;
            EditorInterface.Singleton.PopupDialogCentered(dialog);
        }

        /// <summary>Installs when the command of an export without a window asks for it.</summary>
        public static void InstallFromCommandLine()
        {
            if (_triedFromCommandLine || WebProgress.HasWindow || !WebDotNet.UsesOwnFolder
                || Array.IndexOf(Godot.OS.GetCmdlineUserArgs(), CommandLineArgument) < 0)
            {
                return;
            }
            _triedFromCommandLine = true;
            string? error = Install();
            if (error != null)
                GD.PushError(error);
        }

        /// <returns>What went wrong, or null.</returns>
        private static string? Install()
        {
            string folder = WebDotNet.OwnFolder;
            string archive = folder + ".download";
            bool isFinished = false;
            try
            {
                using var progress = new WebProgress("Install .NET 12".TTR(), 3, 100);
                WebFiles.DeleteFolder(folder);
                Directory.CreateDirectory(WebDotNet.HomeFolder);

                progress.Start("Downloading .NET 12".TTR(), 1, 0);
                string name = GetArchiveName();
                Download(name, archive, progress);

                progress.Start("Unpacking .NET 12".TTR(), 2, 50);
                if (OS.IsWindows)
                    WebFiles.Unpack(archive, folder, progress);
                else
                    UnpackTar(archive, folder, progress);
                File.Delete(archive);

                progress.Start("Installing the web tools".TTR(), 3, 60);
                InstallWorkload(folder, progress);

                File.WriteAllText(WebDotNet.OwnFolderMarker, WebBuildSettings.Instance.DotNetVersion);
                isFinished = true;
                return null;
            }
            catch (OperationCanceledException)
            {
                return null;
            }
            catch (Exception e)
            {
                if (e is not WebExportException)
                    Console.Error.WriteLine(e);
                return ".NET 12 was not installed:".TTR() + "\n" + e.Message;
            }
            finally
            {
                if (!isFinished)
                {
                    WebFiles.TryDeleteFile(archive);
                    WebFiles.TryDeleteFolder(folder);
                }
                WebDotNet.IsReady(useLastCheck: false);
            }
        }

        private static string GetArchiveName()
        {
            string system = OS.IsWindows ? "win" : OS.IsMacOS ? "osx" : "linux";
            string processor = RuntimeInformation.OSArchitecture == Architecture.Arm64 ? "arm64" : "x64";
            string extension = OS.IsWindows ? "zip" : "tar.gz";
            return $"dotnet-sdk-{WebBuildSettings.Instance.DotNetVersion}-{system}-{processor}.{extension}";
        }

        private static void Download(string name, string archive, WebProgress progress)
        {
            var settings = WebBuildSettings.Instance;
            long received = 0;
            long total = 0;
            using var cancellation = new CancellationTokenSource();
            Task<string> task = Task.Run(async () =>
            {
                using var client = new System.Net.Http.HttpClient();
                string checksum = await client.GetStringAsync(
                    $"{settings.DotNetChecksumUrl}/Sdk/{settings.DotNetVersion}/{name}.sha512", cancellation.Token);
                using HttpResponseMessage response = await client.GetAsync(
                    $"{settings.DotNetUrl}/Sdk/{settings.DotNetVersion}/{name}",
                    HttpCompletionOption.ResponseHeadersRead, cancellation.Token);
                response.EnsureSuccessStatusCode();
                Volatile.Write(ref total, response.Content.Headers.ContentLength ?? 0);

                await using Stream source = await response.Content.ReadAsStreamAsync(cancellation.Token);
                await using var file = new FileStream(archive, FileMode.Create);
                using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA512);
                byte[] buffer = new byte[1 << 18];
                int count;
                while ((count = await source.ReadAsync(buffer, cancellation.Token)) > 0)
                {
                    hash.AppendData(buffer, 0, count);
                    await file.WriteAsync(buffer.AsMemory(0, count), cancellation.Token);
                    Interlocked.Add(ref received, count);
                }
                string expected = checksum.Split(' ', 2)[0].Trim();
                return expected.Equals(Convert.ToHexString(hash.GetHashAndReset()), StringComparison.OrdinalIgnoreCase)
                    ? string.Empty
                    : "The download is damaged. Try it again.".TTR();
            });

            try
            {
                while (!task.Wait(50))
                {
                    long all = Volatile.Read(ref total);
                    long now = Interlocked.Read(ref received);
                    progress.Update("{0} of {1} MB".TTR().Replace("{0}", (now / 1_000_000).ToString())
                            .Replace("{1}", (all / 1_000_000).ToString()),
                        all > 0 ? (int)(50 * now / all) : 0);
                }
            }
            catch (OperationCanceledException)
            {
                cancellation.Cancel();
                // The file has to be closed before it is deleted.
                Task.WaitAny(new Task[] { task }, 5000);
                throw;
            }
            catch (AggregateException e)
            {
                throw new WebExportException(e.GetBaseException().Message);
            }
            if (task.Result.Length > 0)
                throw new WebExportException(task.Result);
        }

        private static void UnpackTar(string archive, string folder, WebProgress progress)
        {
            Directory.CreateDirectory(folder);
            using var unzipped = new GZipStream(File.OpenRead(archive), CompressionMode.Decompress);
            using var cancellation = new CancellationTokenSource();
            // The archives for Linux and macOS hold symbolic links. This method makes them, keeps the permission to run
            // a program, and refuses a file or a link that leads out of the folder.
            Task task = Task.Run(() =>
                TarFile.ExtractToDirectoryAsync(unzipped, folder, overwriteFiles: true, cancellation.Token));
            try
            {
                while (!task.Wait(50))
                    progress.Update();
            }
            catch (OperationCanceledException)
            {
                cancellation.Cancel();
                // The files have to be closed before they are deleted.
                Task.WaitAny(new[] { task }, 5000);
                throw;
            }
            catch (AggregateException e)
            {
                throw new WebExportException(e.GetBaseException().Message);
            }
        }

        private static void InstallWorkload(string folder, WebProgress progress)
        {
            string configuration = WebProgramBuilder.WriteNuGetConfig();
            string program = Path.Combine(folder, OS.IsWindows ? "dotnet.exe" : "dotnet");
            var arguments = new List<string>
            {
                "workload", "install", WebBuildSettings.Instance.Workload, "--skip-manifest-update",
                "--configfile", configuration,
            };
            var (exitCode, output) = WebProcess.Run(program, arguments, Path.GetDirectoryName(configuration)!,
                WebDotNet.GetBaseEnvironment(folder), progress);
            if (exitCode != 0)
                throw new WebExportException(WebProgramBuilder.GetLastLines(output));
        }
    }
}
