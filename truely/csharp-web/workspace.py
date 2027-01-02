"""The folder that holds all tools and results, and how programs run in it."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import time
from collections.abc import Sequence
from pathlib import Path

KIT = Path(__file__).resolve().parent
ENGINE = KIT.parents[1]

EDITOR = ENGINE / "bin/godot.windows.editor.x86_64.mono.console.exe"
WEB_TEMPLATE = ENGINE / "bin/godot.web.template_release.wasm32.nothreads.mono.zip"

# The editor exports a game in the same way. What both have to know stands in its folder, once.
SHARED = ENGINE / "modules/mono/editor/GodotTools/GodotTools/Export/Web"
WEB_BUILD = json.loads((SHARED / "web_build.json").read_text(encoding="utf-8"))

WINDOWS = sys.platform == "win32"
PROGRAM = ".exe" if WINDOWS else ""


class StepError(Exception):
    """Something the person can repair. Its text says how."""


class Workspace:
    """The folder with all tools and results, and the programs that run in it."""

    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.dotnet = folder / "dotnet12"
        self.packages = folder / "nuget-packages"
        self.engine_packages = folder / "engine-packages"
        self.nuget_config = folder / "NuGet.config"
        self.cache = folder / "emscripten-cache"
        self.web_parts = folder / "web-parts"

    def environment(self) -> dict[str, str]:
        """The variables of a .NET that knows only this folder."""
        return {
            **os.environ,
            "NUGET_PACKAGES": str(self.packages),
            "DOTNET_NOLOGO": "1",
            "DOTNET_CLI_UI_LANGUAGE": "en",
        }

    def web_environment(self) -> dict[str, str]:
        """The same with .NET 12 and the Emscripten that comes with it."""
        packs = self.dotnet / "packs"
        tools = self.find(packs, "Microsoft.NET.Runtime.Emscripten.*.Sdk.*/*/tools")
        emscripten = tools / "emscripten"
        path = [self.dotnet, emscripten, tools / "bin"]
        variables = {
            **self.environment(),
            "DOTNET_ROOT": str(self.dotnet),
            "DOTNET_MULTILEVEL_LOOKUP": "0",
            "DOTNET_EMSCRIPTEN_LLVM_ROOT": str(tools / "bin"),
            "DOTNET_EMSCRIPTEN_BINARYEN_ROOT": str(tools),
            "DOTNET_EMSCRIPTEN_NODE_JS": str(
                self.find(packs, f"Microsoft.NET.Runtime.Emscripten.*.Node.*/*/tools/bin/node{PROGRAM}")
            ),
            "EM_CONFIG": str(emscripten / ".emscripten"),
            "EM_CACHE": str(self.cache),
            "FROZEN_CACHE": "",
            "PATH": os.pathsep.join([*map(str, path), os.environ["PATH"]]),
        }
        # For Linux .NET brings no Python, Emscripten takes the one of the computer.
        if sys.platform != "linux":
            python = "python.exe" if WINDOWS else "bin/python3"
            variables["EMSDK_PYTHON"] = str(
                self.find(packs, f"Microsoft.NET.Runtime.Emscripten.*.Python.*/*/tools/{python}")
            )
        return variables

    def run(self, title: str, command: Sequence[object], cwd: Path, env: dict[str, str]) -> str:
        """Runs one program, says how long it took and returns what it wrote. A failed one ends everything."""
        log = self.folder / "logs" / (re.sub(r"\W+", "-", title.lower()) + ".log")
        log.parent.mkdir(parents=True, exist_ok=True)
        print(f"  {title} ...", end="", flush=True)
        start = time.monotonic()
        program = shutil.which(str(command[0]), path=env["PATH"]) or str(command[0])
        with open(log, "w", encoding="utf-8") as file:
            try:
                code = subprocess.run(
                    [program, *map(str, command[1:])], cwd=cwd, env=env, stdout=file, stderr=subprocess.STDOUT
                ).returncode
            except FileNotFoundError:
                raise StepError(f"The program `{command[0]}` is not installed.") from None
        text = log.read_text(encoding="utf-8", errors="replace")
        print(f" {time.monotonic() - start:.0f} s" if code == 0 else " failed")
        if code != 0:
            lines = text.splitlines()
            errors = [line for line in lines if re.search(r"\berror\b", line, re.IGNORECASE)]
            raise StepError("\n".join([*(errors or lines)[-12:], f"\nAll of it: {log}"]))
        return text

    @staticmethod
    def find(folder: Path, pattern: str) -> Path:
        found = sorted(folder.glob(pattern))
        if not found:
            raise StepError(f"`{pattern}` is missing in {folder}. Run `setup` first.")
        return found[-1]
