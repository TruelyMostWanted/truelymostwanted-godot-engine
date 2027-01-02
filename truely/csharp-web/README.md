# C# games for the web

The editor turns a game written in C# into a page for the browser, at **Project > Export > Web**. This script does the same from the command line, and it builds the web parts of the engine from the source. The full guide: [C# web export: start here](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/CSharp-Web-Start-Here).

> An experiment: it needs an alpha version of .NET 12, and it was only tried on Windows. Linux and macOS have only `setup` and `template`.

```
python truely/csharp-web/csharp_web.py setup
python truely/csharp-web/csharp_web.py engine
python truely/csharp-web/csharp_web.py game truely/csharp-web/example
python truely/csharp-web/csharp_web.py serve truely/csharp-web/example
```

| Command | When | What it does |
|---|---|---|
| `setup` | once | downloads .NET 12 with its web tools |
| `engine` | once for each version of the engine | builds the editor, the C# packages and the web parts of the engine |
| `template` | on a server | builds only the web parts, as the export template of the editor |
| `game <folder>` | after every change of the game | compiles the C# code, links it with the engine, packs the files |
| `game <folder> --small` | before you publish | the same with a smaller file, takes minutes |
| `game <folder> --zip` | for itch.io | the same, and a ZIP file of the page |
| `serve <folder>` | to play | shows the page on this computer |

Everything lies in the folder `csharp-web` beside the engine. Delete it, and all is gone.

| File | For |
|---|---|
| `csharp_web.py` | the script with its commands |
| `workspace.py` | the folder with tools and results, and how programs run in it |
| `dotnet_installer.py` | `setup` |
| `engine_builder.py` | `engine` |
| `game_builder.py` | `game` |
| `web_server.py` | `serve` |
| `index.html` | the page of the game |
| `example/` | a forest with `SpriteLayer`, written in C#, with seven measurements |

The editor and the script share three files, in `modules/mono/editor/GodotTools/GodotTools/Export/Web`:

| File | For |
|---|---|
| `web_build.json` | the version of .NET 12, its download, the libraries and options of the link |
| `web.targets` | the settings of .NET for the web |
| `NuGet.config.template` | where .NET finds its packages |
