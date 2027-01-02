# C# games for the web

The files for [How to build a C# game for the web](https://github.com/TruelyMostWanted/truelymostwanted-godot-engine/wiki/How-To-Build-CSharp-For-The-Web), ready to copy.

> An experiment: it needs an alpha version of .NET 12.

| File | For |
|---|---|
| `NuGet.config` | where the packages come from |
| `env.sh` | loads .NET 12 and its Emscripten in one terminal |
| `stub.c` | an empty Windows function that `GodotSharp` names and the browser never calls |
| `link.py` | links the engine and the game into `index.wasm` |
| `index.html` | the page of the game |
| `example/` | a forest with `SpriteLayer`, written in C#, with seven measurements. Its `Game.csproj` and `export_presets.cfg` are the ones of the guide. |
