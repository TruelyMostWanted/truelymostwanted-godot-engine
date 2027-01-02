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

Tools and pages lie in the folder `csharp-web` beside the engine. Delete it, and they are gone.

> `engine` builds inside the engine. It replaces an editor that is already in `bin` with a simpler one: without D3D12, ANGLE and AccessKit.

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

## Origin

Two pull requests for Godot were the start of this work, both under the MIT license, as Godot itself:

- [A draft](https://github.com/godotengine/godot/pull/127107) by dmkk3r: the idea of linking .NET into the engine, and the functions in `platform/web/js/libs/library_godot_dotnet.js`.
- [Another one](https://github.com/godotengine/godot/pull/123842) by NoctemCat: the layout of the shared types in `modules/mono/interop_types.h`.
