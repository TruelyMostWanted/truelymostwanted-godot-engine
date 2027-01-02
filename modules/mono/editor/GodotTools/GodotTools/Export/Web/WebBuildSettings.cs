using System;
using System.IO;
using System.Linq;
using System.Text.Json;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// The facts of the web build, from <c>web_build.json</c>. The Python script of
    /// <c>truely/csharp-web</c> reads the same file, so the version of .NET stands in one place.
    /// </summary>
    internal sealed class WebBuildSettings
    {
        private static WebBuildSettings? _instance;

        public static WebBuildSettings Instance => _instance ??= new WebBuildSettings();

        public string DotNetVersion { get; }
        public string DotNetUrl { get; }
        public string DotNetChecksumUrl { get; }
        public string Workload { get; }
        public (string Old, string New) RenamedSymbol { get; }
        public string[] RuntimeLibraries { get; }
        public string[] QuickLinkLeaveOut { get; }
        public string[] QuickLinkAdd { get; }

        private WebBuildSettings()
        {
            using var document = JsonDocument.Parse(ReadResource("web_build.json"));
            var root = document.RootElement;
            DotNetVersion = ReadString(root, "dotnet_version");
            DotNetUrl = ReadString(root, "dotnet_url");
            DotNetChecksumUrl = ReadString(root, "dotnet_checksum_url");
            Workload = ReadString(root, "workload");
            string[] names = ReadStrings(root, "renamed_symbol");
            RenamedSymbol = (names[0], names[1]);
            RuntimeLibraries = ReadStrings(root, "runtime_libraries");
            var quickLink = root.GetProperty("quick_link");
            QuickLinkLeaveOut = ReadStrings(quickLink, "leave_out");
            QuickLinkAdd = ReadStrings(quickLink, "add");
        }

        /// <summary>Reads a file of the folder <c>Export/Web</c>, which is part of this assembly.</summary>
        public static string ReadResource(string name)
        {
            using Stream stream = typeof(WebBuildSettings).Assembly.GetManifestResourceStream(name)
                                  ?? throw new InvalidOperationException($"The file {name} is missing in GodotTools.");
            using var reader = new StreamReader(stream);
            return reader.ReadToEnd();
        }

        private static string ReadString(JsonElement element, string name) => element.GetProperty(name).GetString()!;

        private static string[] ReadStrings(JsonElement element, string name) =>
            element.GetProperty(name).EnumerateArray().Select(value => value.GetString()!).ToArray();
    }
}
