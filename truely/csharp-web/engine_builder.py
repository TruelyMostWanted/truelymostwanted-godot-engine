"""Builds all that every game shares."""

from __future__ import annotations

import shutil
import sys

from workspace import EDITOR, ENGINE, Workspace


class EngineBuilder:
    def __init__(self, work: Workspace, jobs: int) -> None:
        self.work = work
        self.jobs = jobs

    def build(self) -> None:
        """Builds all that every game shares: the editor, the C# packages and the web parts."""
        web_env = self.work.web_environment()
        env = self.work.environment()
        options = ["module_mono_enabled=yes", "scu_build=yes", "debug_symbols=no", "lto=none", f"-j{self.jobs}"]
        windows = ["d3d12=no", "angle=no", "accesskit=no", "winrt=no"]
        self.work.run(
            "Build the editor", ["scons", "platform=windows", "target=editor", *windows, *options], ENGINE, env
        )
        self.work.run(
            "Make the C# glue", [EDITOR, "--headless", "--generate-mono-glue", "modules/mono/glue"], ENGINE, env
        )

        # Packages that are built again keep their version, so .NET would go on with the old copies.
        for old in self.work.packages.glob("godot*"):
            shutil.rmtree(old)
        script = "modules/mono/build_scripts/build_assemblies.py"
        target = [
            "--godot-output-dir=./bin",
            "--godot-platform=windows",
            "--push-nupkgs-local",
            self.work.engine_packages,
        ]
        self.work.run("Build the C# packages", [sys.executable, script, *target], ENGINE, env)
        # .NET looks for the SDK of a project only in the folders above the project. An empty project
        # in this folder unpacks our packages, and then every game finds them.
        probe = self.work.folder / "probe"
        probe.mkdir(exist_ok=True)
        (probe / "Probe.csproj").write_text('<Project Sdk="Godot.NET.Sdk/4.8.0" />\n', encoding="utf-8")
        (probe / "project.godot").write_text("config_version=5\n", encoding="utf-8")
        self.work.run(
            "Unpack the C# packages", ["dotnet", "restore", "Probe.csproj", "-p:TargetFramework=net11.0"], probe, env
        )

        web = ["scons", "platform=web", "target=template_release", "threads=no", *options]
        self.work.run("Build the web parts of the engine", web, ENGINE, web_env)
