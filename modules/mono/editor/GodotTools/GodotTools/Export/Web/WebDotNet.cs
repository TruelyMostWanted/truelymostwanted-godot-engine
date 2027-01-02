using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using Godot;
using GodotTools.Internals;
using Environment = System.Environment;
using OS = GodotTools.Utils.OS;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// .NET 12 with its web tools, in a folder of the editor. The .NET of the computer is never used or changed.
    /// </summary>
    internal sealed partial class WebDotNet
    {
        public const string FolderSetting = "export/web/dotnet_sdk_path";

        [GeneratedRegex(@"^Microsoft\.NET\.Runtime\.Emscripten\.(\d+\.\d+\.\d+)\.Sdk\.")]
        private static partial Regex EmscriptenPackRegex();

        private static (string Folder, bool IsComplete, long Time) _lastCheck = (string.Empty, false, 0);

        private readonly string _emscriptenTools;
        private readonly string _packVersion;
        private readonly string _cache;

        /// <summary>Everything the web export keeps: .NET 12, packages, caches. It can be deleted at any time.</summary>
        public static string HomeFolder =>
            Path.Combine(EditorInterface.Singleton.GetEditorPaths().GetDataDir(), "dotnet_web");

        /// <summary>Where the editor installs .NET 12.</summary>
        public static string OwnFolder => Path.Combine(HomeFolder, "sdk");

        /// <summary>The installer writes it last. Without it an installation is not finished.</summary>
        public static string OwnFolderMarker => Path.Combine(OwnFolder, "installed.txt");

        public static string PackagesFolder => Path.Combine(HomeFolder, "packages");

        private static string FolderFromSettings =>
            ((string)EditorInterface.Singleton.GetEditorSettings().GetSetting(FolderSetting)).Trim();

        /// <summary>False when the user wants a folder of their own.</summary>
        public static bool UsesOwnFolder => FolderFromSettings.Length == 0;

        public string Folder { get; }
        public string Program { get; }
        public string EmscriptenVersion { get; }

        /// <summary>The version of the packages of .NET, for example <c>alpha.1.26631.108</c>.</summary>
        public string VersionSuffix { get; }

        /// <exception cref="WebExportException">.NET 12 or its web tools are missing.</exception>
        public WebDotNet()
        {
            if (!IsReady(useLastCheck: false))
                throw new WebExportException(DescribeMissing());

            Folder = UsesOwnFolder ? OwnFolder : FolderFromSettings;
            Program = GetProgram(Folder);
            string version = Path.GetFileName(FindSdk(Folder)!);
            VersionSuffix = version.Contains('-') ? version[(version.IndexOf('-') + 1)..] : string.Empty;
            string pack = FindEmscriptenPack(Folder)!;
            _packVersion = EmscriptenPackRegex().Match(Path.GetFileName(pack)).Groups[1].Value;
            _emscriptenTools = Path.Combine(FindVersion(pack), "tools");
            // The compiler is newer than the name of its pack: 6.0.3 in the pack 6.0.2.
            EmscriptenVersion = File.ReadAllText(Path.Combine(_emscriptenTools, "emscripten", "emscripten-version.txt"))
                .Trim().Trim('"');
            _cache = Path.Combine(HomeFolder, $"emscripten-{_packVersion}");
        }

        /// <summary>Is .NET 12 there? The export window asks in every frame, so the answer is kept for a moment.</summary>
        public static bool IsReady(bool useLastCheck = true)
        {
            string folder = UsesOwnFolder ? OwnFolder : FolderFromSettings;
            long now = Environment.TickCount64;
            if (useLastCheck && _lastCheck.Folder == folder && now - _lastCheck.Time < 2000)
                return _lastCheck.IsComplete;

            bool isComplete = File.Exists(GetProgram(folder)) && FindSdk(folder) != null && FindEmscriptenPack(folder) != null;
            if (isComplete && UsesOwnFolder)
            {
                // Another version of the editor may need another version of .NET.
                isComplete = File.Exists(OwnFolderMarker)
                             && File.ReadAllText(OwnFolderMarker) == WebBuildSettings.Instance.DotNetVersion;
            }
            _lastCheck = (folder, isComplete, now);
            return isComplete;
        }

        public static string DescribeMissing()
        {
            if (!UsesOwnFolder)
            {
                return ("The folder in the Editor Setting \"export/web/dotnet_sdk_path\" holds no .NET 12 with its web " +
                        "tools. Correct it, or leave it empty to use the .NET 12 of the editor.").TTR();
            }
            if (!WebProgress.HasWindow
                && Array.IndexOf(Godot.OS.GetCmdlineUserArgs(), WebDotNetInstaller.CommandLineArgument) >= 0)
            {
                return "The installation of .NET 12 with its web tools failed: look at the message above and try again.";
            }
            return WebProgress.HasWindow
                ? ".NET 12 with its web tools is missing. C# games for the web need it: click \"Install .NET 12\" in the export window.".TTR()
                : (".NET 12 with its web tools is missing. C# games for the web need it: add " +
                   $"\"-- {WebDotNetInstaller.CommandLineArgument}\" to the end of this command.");
        }

        /// <summary>The variables of a .NET that knows only the folder of the editor.</summary>
        public static Dictionary<string, string> GetBaseEnvironment(string folder) => new()
        {
            ["NUGET_PACKAGES"] = PackagesFolder,
            ["DOTNET_ROOT"] = folder,
            ["DOTNET_MULTILEVEL_LOOKUP"] = "0",
            ["DOTNET_NOLOGO"] = "1",
            ["DOTNET_CLI_UI_LANGUAGE"] = "en",
            ["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1",
            ["DOTNET_ADD_GLOBAL_TOOLS_TO_PATH"] = "0",
            ["DOTNET_GENERATE_ASPNET_CERTIFICATE"] = "0",
            // No server stays behind, it would keep the files of this folder open.
            ["MSBUILDDISABLENODEREUSE"] = "1",
        };

        /// <summary>The same with Emscripten, which comes with .NET.</summary>
        public Dictionary<string, string> GetEnvironment()
        {
            string bin = Path.Combine(_emscriptenTools, "bin");
            string emscripten = Path.Combine(_emscriptenTools, "emscripten");
            var environment = GetBaseEnvironment(Folder);
            environment["DOTNET_EMSCRIPTEN_LLVM_ROOT"] = bin;
            environment["DOTNET_EMSCRIPTEN_BINARYEN_ROOT"] = _emscriptenTools;
            environment["DOTNET_EMSCRIPTEN_NODE_JS"] =
                Path.Combine(FindToolPack("Node"), "tools", "bin", OS.IsWindows ? "node.exe" : "node");
            environment["EM_CONFIG"] = Path.Combine(emscripten, ".emscripten");
            environment["EM_CACHE"] = _cache;
            environment["FROZEN_CACHE"] = string.Empty;
            environment["PATH"] = string.Join(Path.PathSeparator, Folder, emscripten, bin,
                Environment.GetEnvironmentVariable("PATH"));
            environment["EMSDK_PYTHON"] = GetPython();
            return environment;
        }

        /// <summary>The program and the first arguments that start the linker of Emscripten.</summary>
        public (string Program, string[] Arguments) GetLinker() =>
            (GetPython(), new[] { "-E", Path.Combine(_emscriptenTools, "emscripten", "em++.py") });

        /// <summary>Emscripten writes into its cache. With a copy the files of .NET stay as they were.</summary>
        public void PrepareCache(WebProgress progress)
        {
            if (Directory.Exists(_cache))
                return;
            string source = Path.Combine(FindToolPack("Cache"), "tools", "emscripten", "cache");
            string unfinished = _cache + ".new";
            WebFiles.DeleteFolder(unfinished);
            foreach (string file in Directory.EnumerateFiles(source, "*", SearchOption.AllDirectories))
            {
                string copy = Path.Combine(unfinished, Path.GetRelativePath(source, file));
                Directory.CreateDirectory(Path.GetDirectoryName(copy)!);
                File.Copy(file, copy);
                progress.Update();
            }
            WebFiles.MoveFolder(unfinished, _cache);
        }

        // The packs for Windows and macOS bring a Python, on Linux it is the one of the computer.
        private string GetPython()
        {
            if (!OS.IsWindows && !OS.IsMacOS)
                return OS.PathWhich("python3") ?? throw new WebExportException("Python 3 is missing. C# games for the web need it: install it on this computer.".TTR());
            string tools = Path.Combine(FindToolPack("Python"), "tools");
            return OS.IsWindows ? Path.Combine(tools, "python.exe") : Path.Combine(tools, "bin", "python3");
        }

        private string FindToolPack(string kind)
        {
            string name = $"Microsoft.NET.Runtime.Emscripten.{_packVersion}.{kind}.";
            string? pack = Directory.EnumerateDirectories(Path.Combine(Folder, "packs"), name + "*").FirstOrDefault();
            if (pack == null)
                throw new WebExportException($"The part \"{name}\" of the web tools is missing in {Folder}.");
            return FindVersion(pack);
        }

        private static string GetProgram(string folder) => Path.Combine(folder, OS.IsWindows ? "dotnet.exe" : "dotnet");

        private static string FindVersion(string pack) =>
            Directory.EnumerateDirectories(pack).OrderBy(path => path, StringComparer.Ordinal).Last();

        private static string? FindSdk(string folder)
        {
            string sdks = Path.Combine(folder, "sdk");
            return Directory.Exists(sdks)
                ? Directory.EnumerateDirectories(sdks, "12.*").OrderBy(path => path, StringComparer.Ordinal).LastOrDefault()
                : null;
        }

        private static string? FindEmscriptenPack(string folder)
        {
            string packs = Path.Combine(folder, "packs");
            return Directory.Exists(packs)
                ? Directory.EnumerateDirectories(packs)
                    .FirstOrDefault(path => EmscriptenPackRegex().IsMatch(Path.GetFileName(path)))
                : null;
        }
    }
}
