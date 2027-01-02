using System;
using Godot;
using GodotTools.Export.Web;

namespace GodotTools.Export
{
    // What EditorExportPlatformWeb calls by name, see platform/web/export/web_dotnet_export.cpp.
    public partial class ExportPlugin
    {
        // Plugins that say no here are not asked for the visibility of their options.
        public override bool _SupportsPlatform(EditorExportPlatform platform) => IsWeb(platform);

        public override bool _GetExportOptionVisibility(EditorExportPlatform platform, string option)
        {
            // On the web the C# code is a part of the program: no assemblies, no symbol files.
            return !IsWeb(platform) || option is not ("dotnet/include_debug_symbols" or "dotnet/embed_build_outputs");
        }

        /// <summary>Names the missing tool, in one sentence. Empty when a game can be exported.</summary>
        public string FindWebProblem()
        {
            if (!WebDotNet.IsReady())
                WebDotNetInstaller.InstallFromCommandLine();
            return WebDotNet.IsReady() ? string.Empty : WebDotNet.DescribeMissing();
        }

        /// <summary>Can the editor get the missing tool by itself?</summary>
        public bool CanInstallWebTools() => WebDotNet.UsesOwnFolder && !WebDotNet.IsReady();

        public void InstallWebTools(Callable finished) =>
            WebDotNetInstaller.InstallAfterQuestion(() => finished.Call());

        /// <summary>Compiles and links the game. Returns the folder with <c>program.js</c> and <c>program.wasm</c>,
        /// or nothing after an error or when the user canceled.</summary>
        public string BuildWebProgram(EditorExportPlatform platform, string templatePath, bool isDebug, bool isQuick, int stepCount) =>
            new WebProgramBuilder(platform, templatePath, isDebug, isQuick).Build(stepCount);

        private static bool IsWeb(EditorExportPlatform platform) =>
            platform.GetOsName().Equals(Utils.OS.Platforms.Web, StringComparison.OrdinalIgnoreCase);
    }
}
