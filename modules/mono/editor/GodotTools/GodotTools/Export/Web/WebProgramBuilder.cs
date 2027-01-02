using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Godot;
using GodotTools.Build;
using GodotTools.Internals;
using GodotTools.ProjectEditor;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// Makes one program of the engine, .NET and the C# code of the game: <c>program.js</c> and <c>program.wasm</c>.
    /// </summary>
    internal sealed partial class WebProgramBuilder
    {
        private const string CompileCategory = "Compile C#";
        private const string ExportCategory = "Export";

        // C:\game\Main.cs(10,5): error CS1002: ; expected [C:\game\Game.csproj]
        [GeneratedRegex(@"^\s*(?<file>[^\n]*?)(?:\((?<line>\d+)[\d,-]*\))?\s*:\s*(?:\w+ )?error\s*(?<code>\w*)\s*:\s*(?<text>[^\n]*?)(?:\s\[[^\]\n]*\])?\s*$",
            RegexOptions.Multiline)]
        private static partial Regex ErrorRegex();

        [GeneratedRegex(@"^\s*(?<text>.*?warning IL\d+: .*?)(?:\s\[[^\]]*\])?\s*$", RegexOptions.Multiline)]
        private static partial Regex TrimWarningRegex();

        private readonly EditorExportPlatform _platform;
        private readonly string _templatePath;
        private readonly string _configuration;
        private readonly bool _isQuick;

        /// <param name="platform">Gets the messages.</param>
        /// <param name="templatePath">The export template with the web parts of the engine.</param>
        /// <param name="isDebug">Compiles with the configuration <c>ExportDebug</c>.</param>
        /// <param name="isQuick">Links in seconds and makes a bigger file.</param>
        public WebProgramBuilder(EditorExportPlatform platform, string templatePath, bool isDebug, bool isQuick)
        {
            _platform = platform;
            _templatePath = templatePath;
            _configuration = isDebug ? "ExportDebug" : "ExportRelease";
            _isQuick = isQuick;
        }

        private static string SettingsFolder => Path.Combine(WebDotNet.HomeFolder, "settings");
        private static string ProjectFolder => Path.GetDirectoryName(GodotSharpDirs.ProjectCsProjPath)!;
        private static string OutputFolder => Path.Combine(ProjectFolder, ".godot", "mono", "temp", "web");

        /// <param name="stepCount">All steps of the export. The first three are done here.</param>
        /// <returns>The folder with the two files. Empty after an error, which is a message of the platform then,
        /// or when the user canceled.</returns>
        public string Build(int stepCount)
        {
            try
            {
                using var progress = new WebProgress("Exporting for Web".TTR(), stepCount, stepCount);
                progress.Start("Checking the tools".TTR(), 1);
                var dotnet = new WebDotNet();
                string webParts = UnpackTemplate(progress);
                CheckEmscripten(dotnet, webParts);
                dotnet.PrepareCache(progress);
                UnpackEnginePackages(dotnet, progress);

                progress.Start("Compiling the C# code".TTR(), 2);
                byte[]? library = Compile(dotnet, progress);
                if (library == null)
                    return string.Empty;

                progress.Start("Linking the game with the engine".TTR(), 3);
                string runtime = FindRuntime(dotnet);
                var linker = new WebLinker(dotnet.GetLinker(), dotnet.GetEnvironment(), webParts, _isQuick);
                return linker.Link(Path.Combine(OutputFolder, _isQuick ? "quick" : "small"), library,
                    WebBuildSettings.Instance.RuntimeLibraries.Select(name => Path.Combine(runtime, name)).ToList(), progress);
            }
            catch (OperationCanceledException)
            {
                return string.Empty;
            }
            catch (Exception e)
            {
                AddMessage(EditorExportPlatform.ExportMessageType.Error, ExportCategory, e.Message);
                AddNothingWritten();
                if (e is not WebExportException)
                    Console.Error.WriteLine(e);
                return string.Empty;
            }
        }

        private void AddMessage(EditorExportPlatform.ExportMessageType type, string category, string message) =>
            _platform.AddMessage(type, category, message);

        private void AddNothingWritten() => AddMessage(EditorExportPlatform.ExportMessageType.Info, ExportCategory,
            "Nothing was written. The files of your last export are still there.".TTR());

        /// <summary>Unpacks the export template once. The same one is not unpacked again.</summary>
        private string UnpackTemplate(WebProgress progress)
        {
            var file = new FileInfo(_templatePath);
            string key = GetHash(Encoding.UTF8.GetBytes($"{file.FullName}|{file.Length}|{file.LastWriteTimeUtc.Ticks}"));
            string templates = Path.Combine(WebDotNet.HomeFolder, "templates");
            string folder = Path.Combine(templates, key);
            string linkFolder = Path.Combine(folder, "link");
            if (!Directory.Exists(folder))
            {
                string unfinished = folder + ".new";
                WebFiles.DeleteFolder(unfinished);
                try
                {
                    WebFiles.Unpack(_templatePath, unfinished, progress);
                    WebFiles.MoveFolder(unfinished, folder);
                }
                finally
                {
                    WebFiles.TryDeleteFolder(unfinished);
                }
                // Those of older versions of the editor are big and no longer used.
                foreach (string other in Directory.EnumerateDirectories(templates).Where(other => other != folder))
                    WebFiles.TryDeleteFolder(other);
            }
            if (!File.Exists(Path.Combine(linkFolder, "arguments.rsp")))
                throw new WebExportException($"This is no export template for C# on the web: {_templatePath}");
            return linkFolder;
        }

        private static void CheckEmscripten(WebDotNet dotnet, string webParts)
        {
            string needed = File.ReadAllText(Path.Combine(webParts, "emscripten.txt")).Trim();
            if (needed != dotnet.EmscriptenVersion)
            {
                throw new WebExportException(
                    $"The export template was built with Emscripten {needed}, but the .NET 12 in {dotnet.Folder} brings " +
                    $"Emscripten {dotnet.EmscriptenVersion}. Use the export template and the .NET 12 of this editor.");
            }
        }

        /// <summary>Writes where .NET finds its packages: those of the engine come with the editor.</summary>
        public static string WriteNuGetConfig()
        {
            string enginePackages = Path.Combine(GodotSharpDirs.DataEditorToolsDir, "nupkgs");
            string text = WebBuildSettings.ReadResource("NuGet.config.template")
                .Replace("\"engine-packages\"", $"\"{System.Security.SecurityElement.Escape(enginePackages)}\"");
            // .NET takes its version from the first global.json above the folder it starts in. In this folder it finds
            // an empty one, never that of a game.
            WriteSetting("global.json", "{}\n");
            return WriteSetting("NuGet.config", text);
        }

        private static string WriteSetting(string name, string text)
        {
            Directory.CreateDirectory(SettingsFolder);
            string path = Path.Combine(SettingsFolder, name);
            if (!File.Exists(path) || File.ReadAllText(path) != text)
                File.WriteAllText(path, text);
            return path;
        }

        /// <summary>
        /// .NET looks for the SDK of a project only in the folders above the project. An empty project beside our
        /// NuGet.config unpacks the packages of this editor, and then every game finds them.
        /// </summary>
        private static void UnpackEnginePackages(WebDotNet dotnet, WebProgress progress)
        {
            WriteNuGetConfig();
            var packages = new DirectoryInfo(Path.Combine(GodotSharpDirs.DataEditorToolsDir, "nupkgs"));
            if (!packages.Exists)
                throw new WebExportException($"The C# packages of the editor are missing in {packages.FullName}.");
            // Packages that are built again keep their version, so .NET would go on with the old copies.
            string stamp = string.Join('\n', packages.EnumerateFiles("*.nupkg").OrderBy(file => file.Name, StringComparer.Ordinal)
                .Select(file => $"{file.FullName}|{file.Length}|{file.LastWriteTimeUtc.Ticks}"));
            string stampPath = Path.Combine(SettingsFolder, "engine-packages.txt");
            if (File.Exists(stampPath) && File.ReadAllText(stampPath) == stamp)
                return;

            File.Delete(stampPath);
            if (Directory.Exists(WebDotNet.PackagesFolder))
            {
                foreach (string old in Directory.EnumerateDirectories(WebDotNet.PackagesFolder, "godot*"))
                    WebFiles.DeleteFolder(old);
            }
            WriteSetting("Probe.csproj",
                $"<Project Sdk=\"{ProjectGenerator.GodotSdkAttrValue}\">\n  <PropertyGroup>\n" +
                "    <TargetFramework>net12.0</TargetFramework>\n  </PropertyGroup>\n</Project>\n");
            WriteSetting("project.godot", "config_version=5\n");
            var (exitCode, output) = WebProcess.Run(dotnet.Program, new[] { "restore", "Probe.csproj" },
                SettingsFolder, dotnet.GetEnvironment(), progress);
            if (exitCode != 0)
                throw new WebExportException(GetLastLines(output));
            File.WriteAllText(stampPath, stamp);
        }

        /// <summary>Turns the C# code into a static library. The project file of the game is not changed.</summary>
        /// <returns>The library, or null after an error in the C# code.</returns>
        private byte[]? Compile(WebDotNet dotnet, WebProgress progress)
        {
            string project = GodotSharpDirs.ProjectCsProjPath;
            // MSBuild takes the path of a network share for an option when it starts with "//".
            if (OperatingSystem.IsWindows() && project.StartsWith("//", StringComparison.Ordinal))
                project = @"\\" + project[2..];

            string publishFolder = Path.Combine(OutputFolder, $"publish-{_configuration}");
            WebFiles.DeleteFolder(publishFolder);
            var arguments = new List<string>
            {
                "publish", project, "-c", _configuration, "-r", "browser-wasm", "-o", publishFolder,
                "-p:GodotTargetPlatform=web",
                $"-p:RestoreConfigFile={WriteNuGetConfig()}",
                $"-p:BeforeTargetFrameworkInferenceTargets={WriteSetting("web.targets", WebBuildSettings.ReadResource("web.targets"))}",
                "-p:UseSharedCompilation=false",
            };
            if (Internal.GodotIsRealTDouble())
                arguments.Add("-p:GodotFloat64=true");

            string output = string.Empty;
            int exitCode = BuildManager.RunWithPanel(_configuration, (loggerArgument, lineReceived) =>
            {
                arguments.Add(loggerArgument);
                (int result, output) = WebProcess.Run(dotnet.Program, arguments, SettingsFolder, dotnet.GetEnvironment(),
                    progress, lineReceived);
                return result;
            });
            if (exitCode != 0)
            {
                AddCompilerErrors(output);
                AddNothingWritten();
                return null;
            }
            AddTrimWarnings(output);

            string? library = Directory.Exists(publishFolder)
                ? Directory.EnumerateFiles(publishFolder, "*.a").FirstOrDefault()
                : null;
            if (library == null)
                throw new WebExportException("The compiler of .NET made no library.".TTR());

            // .NET and Godot both make a table with this name, for their class `Object`. The table of .NET gets another
            // name of the same length: https://github.com/dotnet/runtime/issues/140166
            byte[] bytes = File.ReadAllBytes(library);
            var (oldName, newName) = WebBuildSettings.Instance.RenamedSymbol;
            byte[] oldBytes = [(byte)oldName.Length, .. Encoding.ASCII.GetBytes(oldName)];
            byte[] newBytes = [(byte)newName.Length, .. Encoding.ASCII.GetBytes(newName)];
            Span<byte> rest = bytes;
            for (int index; (index = rest.IndexOf(oldBytes)) >= 0; rest = rest[(index + newBytes.Length)..])
                newBytes.CopyTo(rest[index..]);
            WebFiles.DeleteFolder(publishFolder);
            return bytes;
        }

        private void AddCompilerErrors(string output)
        {
            const int Limit = 20;
            const EditorExportPlatform.ExportMessageType Error = EditorExportPlatform.ExportMessageType.Error;
            string projectFolder = Path.GetFullPath(ProjectFolder) + Path.DirectorySeparatorChar;
            var errors = ErrorRegex().Matches(output).Select(Describe).Distinct().ToList();
            foreach (string error in errors.Take(Limit))
                AddMessage(Error, CompileCategory, error);
            if (errors.Count == 0)
                AddMessage(Error, CompileCategory, GetLastLines(output));
            AddMessage(EditorExportPlatform.ExportMessageType.Info, CompileCategory,
                "Every message of the compiler: bottom panel MSBuild > Problems.".TTR());

            // The export window turns `res://Main.cs:10` into a link.
            string Describe(Match match)
            {
                string file = match.Groups["file"].Value;
                if (file.StartsWith(projectFolder, StringComparison.OrdinalIgnoreCase))
                    file = "res://" + file[projectFolder.Length..].Replace('\\', '/');
                string line = match.Groups["line"].Success ? ":" + match.Groups["line"].Value : string.Empty;
                return $"{file}{line} - {match.Groups["text"].Value} ({match.Groups["code"].Value})";
            }
        }

        /// <summary>Code that looks for classes by their name may find them no longer after the export.</summary>
        private void AddTrimWarnings(string output)
        {
            var warnings = TrimWarningRegex().Matches(output).Select(match => match.Groups["text"].Value)
                .Where(text => !text.Contains("GodotSharp")).Distinct().ToList();
            if (warnings.Count == 0)
                return;
            AddMessage(EditorExportPlatform.ExportMessageType.Warning, CompileCategory,
                "This code may not run in the browser:".TTR() + "\n" + string.Join('\n', warnings.Take(10)));
        }

        private static string FindRuntime(WebDotNet dotnet)
        {
            string package = Path.Combine(WebDotNet.PackagesFolder, "microsoft.netcore.app.runtime.nativeaot.browser-wasm");
            string? version = Directory.Exists(package)
                ? Directory.EnumerateDirectories(package)
                    .OrderByDescending(path => path.EndsWith(dotnet.VersionSuffix, StringComparison.Ordinal))
                    .ThenByDescending(Directory.GetCreationTimeUtc).FirstOrDefault()
                : null;
            if (version == null)
                throw new WebExportException($"The package of the .NET runtime is missing: {package}");
            return Path.Combine(version, "runtimes", "browser-wasm", "native");
        }

        public static string GetLastLines(string output) =>
            string.Join('\n', output.TrimEnd().Split('\n').TakeLast(12));

        public static string GetHash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes))[..16];
    }
}
