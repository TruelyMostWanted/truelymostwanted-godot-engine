"""Turns one game into a web page."""

from __future__ import annotations

import re
import shutil
import zipfile
from pathlib import Path

from workspace import EDITOR, KIT, SHARED, WEB_BUILD, WEB_TEMPLATE, StepError, Workspace

EXPORT_PRESET = """
[preset.{index}]

name="{name}"
platform="Web"
runnable=true
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter="bin/*,obj/*"
export_path="index.html"

[preset.{index}.options]

variant/extensions_support=false
variant/thread_support=false
"""


class GameBuilder:
    def __init__(self, work: Workspace, game: Path, site: Path) -> None:
        projects = list(game.glob("*.csproj"))
        if not (game / "project.godot").exists() or len(projects) != 1:
            raise StepError(f"{game} has to hold one `project.godot` and one `.csproj`.")
        self.work = work
        self.game = game
        self.project = projects[0]
        self.site = site

    def build(self, small: bool) -> None:
        """Compiles the C# code, links it with the engine and packs the data of the game."""
        if not WEB_TEMPLATE.exists():
            raise StepError("The web parts of the engine are missing. Run `engine` first.")
        # .NET takes its version from the first global.json above the folder it starts in. In the folder of the tools
        # it finds an empty one, never that of the game.
        (self.work.folder / "global.json").write_text("{}\n", encoding="utf-8")
        self.site.mkdir(parents=True, exist_ok=True)
        # It is written again at the very end, so `serve` never shows a page with old and new parts.
        (self.site / "index.html").unlink(missing_ok=True)
        preset = self.ensure_web_preset()
        library = self.compile()
        self.link(library, small)
        self.pack(preset)
        for worklet in ("audio.worklet.js", "audio.position.worklet.js"):
            shutil.copy(self.work.web_parts / f"godot.{worklet}", self.site / f"index.{worklet}")
        shutil.copy(KIT / "index.html", self.site / "index.html")

    def make_archive(self) -> Path:
        """Puts the page into one ZIP file with `index.html` at its top, as itch.io wants it."""
        return Path(shutil.make_archive(str(self.site), "zip", self.site))

    def ensure_web_preset(self) -> str:
        """Returns the name of the export preset for the web. Adds one when there is none."""
        path = self.game / "export_presets.cfg"
        text = path.read_text(encoding="utf-8") if path.exists() else ""
        for section in re.split(r"^(?=\[preset\.\d+\]$)", text, flags=re.MULTILINE):
            if 'platform="Web"' not in section:
                continue
            if re.search(r"^variant/(thread|extensions)_support=true", section, re.MULTILINE):
                raise StepError("Turn off Thread Support and Extensions Support in the export preset for the web.")
            name = re.search(r'^name="(.*)"', section, re.MULTILINE)
            assert name
            # The editor takes the first preset with a name.
            if text.find(f"\n{name[0]}\n") < text.find(section):
                raise StepError(f'Rename the export preset "{name[1]}" for the web, another one has the same name.')
            return name[1]
        used = [int(number) for number in re.findall(r"^\[preset\.(\d+)\]", text, re.MULTILINE)]
        names = re.findall(r'^name="(.*)"', text, re.MULTILINE)
        new_name = next(name for name in ("Web", *(f"Web {i}" for i in range(2, len(names) + 3))) if name not in names)
        with open(path, "a", encoding="utf-8", newline="\n") as file:
            file.write(EXPORT_PRESET.format(index=max(used, default=-1) + 1, name=new_name))
        print(f'  Added the export preset "{new_name}" to the game')
        return new_name

    def compile(self) -> Path:
        """Turns the C# code into a static library. The project file of the game is not changed."""
        command = ["dotnet", "publish", self.project, "-c", "ExportRelease", "-r", "browser-wasm"]
        command += [
            "-p:GodotTargetPlatform=web",
            f"-p:RestoreConfigFile={self.work.nuget_config}",
            f"-p:BeforeTargetFrameworkInferenceTargets={SHARED / 'web.targets'}",
        ]
        output = self.work.run("Compile the C# code", command, self.work.folder, self.work.web_environment())
        for warning in sorted(set(re.findall(r"^(.*warning IL\d+: .*?)(?: \[.*\])?$", output, re.MULTILINE))):
            if "GodotSharp" not in warning:
                print("    will not run in the browser: " + warning.strip())

        libraries = self.game.glob(".godot/mono/temp/**/browser-wasm/native/*.a")
        library = max(libraries, key=lambda path: path.stat().st_mtime, default=None)
        if library is None:
            raise StepError("The compiler of .NET made no library.")
        # .NET and Godot both make a table with the name `_ZTV6Object`, for their class `Object`.
        # The table of .NET gets another name of the same length: https://github.com/dotnet/runtime/issues/140166
        renamed = self.work.folder / "libGame.a"
        old, new = (bytes([len(name)]) + name.encode() for name in WEB_BUILD["renamed_symbol"])
        renamed.write_bytes(library.read_bytes().replace(old, new))
        return renamed

    def link(self, library: Path, small: bool) -> None:
        """Joins engine, .NET and game into one program. The engine is not built again."""
        runtime = self.work.find(
            self.work.packages, "microsoft.netcore.app.runtime.nativeaot.browser-wasm/*/runtimes/browser-wasm/native"
        )
        self.unpack_web_parts()
        link_folder = self.work.web_parts / "link"
        arguments = (link_folder / "arguments.rsp").read_text(encoding="utf-8").splitlines()
        if not small:
            # Without the long optimization at the end, and with the names of the functions for a profiler.
            quick = WEB_BUILD["quick_link"]
            arguments = [argument for argument in arguments if argument.strip('"') not in quick["leave_out"]]
            arguments += quick["add"]
        program = self.site / "program.js"
        libraries = [library, *(runtime / name for name in WEB_BUILD["runtime_libraries"])]
        arguments += [f'"{path.as_posix()}"' for path in libraries]
        arguments += ["-o", f'"{program.as_posix()}"']
        response_file = self.work.folder / "link.rsp"
        response_file.write_text("\n".join(arguments), encoding="utf-8")
        title = "Link engine and game, small version" if small else "Link engine and game, quick version"
        self.work.run(title, ["em++", f"@{response_file.as_posix()}"], link_folder, self.work.web_environment())

        scripts = [path.read_text(encoding="utf-8") for path in (program, link_folder / "engine.js")]
        (self.site / "index.js").write_text("\n".join(scripts), encoding="utf-8", newline="\n")
        program.unlink()
        program.with_suffix(".wasm").replace(self.site / "index.wasm")

    def unpack_web_parts(self) -> None:
        """Unpacks the export template, when it was built again since the last time."""
        folder = self.work.web_parts
        stamp = folder / "built.txt"
        built = str(WEB_TEMPLATE.stat().st_mtime_ns)
        if stamp.exists() and stamp.read_text() == built:
            return
        shutil.rmtree(folder, ignore_errors=True)
        with zipfile.ZipFile(WEB_TEMPLATE) as archive:
            archive.extractall(folder)
        stamp.write_text(built)

    def pack(self, preset: str) -> None:
        """Puts scenes, images and scripts into `index.pck`."""
        env = self.work.environment()
        # The editor reads the exported properties of the scripts from the normal build.
        build = ["dotnet", "build", self.project, "-c", "Debug", f"-p:RestoreConfigFile={self.work.nuget_config}"]
        self.work.run("Build the C# code for the editor", build, self.work.folder, env)
        self.work.run("Import the files", [EDITOR, "--headless", "--path", self.game, "--import"], self.game, env)
        package = self.site / "index.pck"
        package.unlink(missing_ok=True)
        self.work.run(
            "Pack the files",
            [EDITOR, "--headless", "--path", self.game, "--export-pack", preset, package],
            self.game,
            env,
        )
        if not package.exists():
            raise StepError(f"The editor packed nothing. See {self.work.folder / 'logs'}.")
