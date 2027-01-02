#!/usr/bin/env python
"""Turns a Godot game written in C# into a game for the browser.

    python csharp_web.py setup            once: .NET 12 with its web tools
    python csharp_web.py engine           once: the editor, the C# packages and the web parts of the engine
    python csharp_web.py template         only the web parts, as the export template of the editor
    python csharp_web.py game <folder>    after every change: the game becomes a web page
    python csharp_web.py serve <folder>   shows the page in the browser

Tools and pages lie in one folder beside the engine, `csharp-web`. Delete it, and they are gone.
`engine` builds inside the engine: it replaces an editor that is already in `bin` with a simpler one,
without D3D12, ANGLE and AccessKit. The .NET of the computer and the files of the game stay as they are,
except for the export preset "Web", which is added when it is missing.
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from dotnet_installer import DotNetInstaller
from engine_builder import EngineBuilder
from game_builder import GameBuilder
from web_server import serve
from workspace import ENGINE, WINDOWS, StepError, Workspace


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--work", type=Path, default=ENGINE.parent / "csharp-web", help="folder for tools and results")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("setup", help="get .NET 12 with its web tools")
    engine = commands.add_parser("engine", help="build what every game shares")
    template = commands.add_parser("template", help="build only the web parts, as an export template")
    for build in (engine, template):
        build.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) * 3 // 4))
    game = commands.add_parser("game", help="build one game")
    game.add_argument("folder", type=Path, help="the folder with `project.godot`")
    game.add_argument("--small", action="store_true", help="a small file for players, takes minutes")
    game.add_argument("--zip", action="store_true", help="also a ZIP file, ready for itch.io")
    page = commands.add_parser("serve", help="show a built game in the browser")
    page.add_argument("folder", type=Path, help="the folder with `project.godot`")
    page.add_argument("--port", type=int, default=8125)
    arguments = parser.parse_args()

    if not WINDOWS and arguments.command not in ("setup", "template"):
        print("This was only tried on Windows, and the editor is the one of Windows.")
        return 1
    work = Workspace(arguments.work.resolve())
    try:
        if arguments.command == "setup":
            DotNetInstaller(work).install()
        elif arguments.command == "engine":
            EngineBuilder(work, arguments.jobs).build()
        elif arguments.command == "template":
            EngineBuilder(work, arguments.jobs).build_template()
        else:
            folder = arguments.folder.resolve()
            site = work.site(folder)
            if arguments.command == "game":
                builder = GameBuilder(work, folder, site)
                work.claim_site(site, folder)
                builder.build(arguments.small)
                print(f"  Done: {site}, index.wasm has {(site / 'index.wasm').stat().st_size // 1_000_000} MB")
                if arguments.zip:
                    print(f"  ZIP file: {builder.make_archive()}")
            else:
                serve(site, arguments.port)
    except StepError as error:
        print(f"\n{error}", file=sys.stderr)
        return 1
    except OSError as error:
        print(f"\n{error}\nIs the file open in another program, or the disk full?", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
