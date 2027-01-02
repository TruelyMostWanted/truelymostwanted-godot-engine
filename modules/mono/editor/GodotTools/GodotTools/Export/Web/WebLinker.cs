using System.Collections.Generic;
using System.IO;
using System.Linq;
using GodotTools.Internals;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// Joins the engine of an export template with libraries into one program. It knows nothing of C# or the project:
    /// what comes in are a linker, an unpacked template and files.
    /// </summary>
    internal sealed class WebLinker
    {
        private const string CacheKeyFile = "key.txt";

        private readonly (string Program, string[] Arguments) _linker;
        private readonly IReadOnlyDictionary<string, string> _environment;
        private readonly string _webParts;
        private readonly bool _isQuick;

        /// <param name="linker">The program <c>em++</c> and its first arguments.</param>
        /// <param name="environment">The variables Emscripten needs.</param>
        /// <param name="webParts">The unpacked folder <c>link</c> of the export template.</param>
        /// <param name="isQuick">Links in seconds and makes a bigger file.</param>
        public WebLinker((string Program, string[] Arguments) linker, IReadOnlyDictionary<string, string> environment,
            string webParts, bool isQuick)
        {
            _linker = linker;
            _environment = environment;
            _webParts = webParts;
            _isQuick = isQuick;
        }

        /// <summary>Writes <c>program.js</c> and <c>program.wasm</c>. The engine is not built again.</summary>
        /// <param name="folder">Gets the two files.</param>
        /// <param name="game">The library of the game.</param>
        /// <param name="libraries">The files it needs.</param>
        /// <param name="progress">Cancels the linker.</param>
        /// <returns>The folder.</returns>
        public string Link(string folder, byte[] game, IReadOnlyList<string> libraries, WebProgress progress)
        {
            // The same code with the same template gives the same program.
            string key = string.Join('\n', libraries.Prepend(_webParts).Prepend(WebProgramBuilder.GetHash(game)));
            string keyPath = Path.Combine(folder, CacheKeyFile);
            if (File.Exists(keyPath) && File.ReadAllText(keyPath) == key)
                return folder;

            string unfinished = folder + ".new";
            WebFiles.DeleteFolder(folder);
            WebFiles.DeleteFolder(unfinished);
            Directory.CreateDirectory(unfinished);
            try
            {
                string gamePath = Path.Combine(unfinished, "libGame.a");
                string script = Path.Combine(unfinished, "program.js");
                string responseFile = Path.Combine(unfinished, "arguments.rsp");
                File.WriteAllBytes(gamePath, game);
                File.WriteAllLines(responseFile, GetEngineArguments()
                    .Concat(libraries.Prepend(gamePath).Select(Quote))
                    .Append("-o").Append(Quote(script)));

                var (exitCode, output) = WebProcess.Run(_linker.Program,
                    _linker.Arguments.Append("@" + responseFile.Replace('\\', '/')), _webParts, _environment, progress);
                if (exitCode != 0)
                {
                    throw new WebExportException("Game and engine were not linked:".TTR() + "\n" +
                        WebProgramBuilder.GetLastLines(output));
                }

                File.AppendAllText(script, "\n" + File.ReadAllText(Path.Combine(_webParts, "engine.js")));
                File.Delete(gamePath);
                File.Delete(responseFile);
                File.WriteAllText(Path.Combine(unfinished, CacheKeyFile), key);
                WebFiles.MoveFolder(unfinished, folder);
                return folder;
            }
            finally
            {
                WebFiles.TryDeleteFolder(unfinished);
            }
        }

        private IEnumerable<string> GetEngineArguments()
        {
            IEnumerable<string> arguments = File.ReadLines(Path.Combine(_webParts, "arguments.rsp"));
            if (!_isQuick)
                return arguments;
            // Without the long optimization, and with the names of the functions for a profiler.
            var settings = WebBuildSettings.Instance;
            return arguments.Where(argument => !settings.QuickLinkLeaveOut.Contains(argument.Trim('"')))
                .Concat(settings.QuickLinkAdd);
        }

        private static string Quote(string path) => $"\"{path.Replace('\\', '/')}\"";
    }
}
