using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Text;

namespace GodotTools.Export.Web
{
    /// <summary>Runs one program of the web tools. Canceling stops it with all programs it started.</summary>
    internal static class WebProcess
    {
        // The editor sets these for its own .NET (MSBuildLocator). They would lead .NET 12 to the wrong SDK.
        private static readonly string[] _editorVariables =
        {
            "MSBUILD_EXE_PATH", "MSBuildExtensionsPath", "MSBuildSDKsPath", "MSBuildLoadMicrosoftTargetsReadOnly",
            "DOTNET_HOST_PATH", "PLATFORM",
        };

        public static (int ExitCode, string Output) Run(string program, IEnumerable<string> arguments,
            string workingFolder, IReadOnlyDictionary<string, string> environment, WebProgress progress,
            Action<string?>? lineReceived = null)
        {
            var startInfo = new ProcessStartInfo(program, arguments)
            {
                WorkingDirectory = workingFolder,
                RedirectStandardOutput = true,
                RedirectStandardError = true,
                StandardOutputEncoding = Encoding.UTF8,
                StandardErrorEncoding = Encoding.UTF8,
                UseShellExecute = false,
                CreateNoWindow = true,
            };
            foreach (string name in _editorVariables)
                startInfo.Environment.Remove(name);
            foreach (var (name, value) in environment)
                startInfo.Environment[name] = value;

            var output = new StringBuilder();
            using var process = new Process { StartInfo = startInfo };
            process.OutputDataReceived += (_, line) => Append(line.Data);
            process.ErrorDataReceived += (_, line) => Append(line.Data);
            if (Godot.OS.IsStdOutVerbose())
                Console.WriteLine($"Running: {program} {string.Join(' ', startInfo.ArgumentList)}");
            try
            {
                process.Start();
            }
            catch (Win32Exception e)
            {
                throw new WebExportException($"The program \"{program}\" does not start: {e.Message}");
            }
            process.BeginOutputReadLine();
            process.BeginErrorReadLine();

            try
            {
                while (!process.WaitForExit(50))
                    progress.Update();
            }
            catch (OperationCanceledException)
            {
                process.Kill(entireProcessTree: true);
                process.WaitForExit(5000);
                throw;
            }
            process.WaitForExit(); // Waits for the last lines of the output.

            lock (output)
                return (process.ExitCode, output.ToString());

            void Append(string? line)
            {
                if (line == null)
                    return;
                lock (output)
                    output.Append(line).Append('\n');
                lineReceived?.Invoke(line);
                if (Godot.OS.IsStdOutVerbose())
                    Console.WriteLine(line);
            }
        }
    }
}
