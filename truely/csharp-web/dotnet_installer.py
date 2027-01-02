"""Gets .NET 12 with its web tools."""

from __future__ import annotations

import hashlib
import shutil
import urllib.request
import zipfile

from workspace import KIT, StepError, Workspace

# .NET 12 is an alpha version. Another one brings another Emscripten, so both are tried together.
DOTNET_VERSION = "12.0.100-alpha.1.26631.108"
DOTNET_URL = "https://ci.dot.net/public"


class DotNetInstaller:
    def __init__(self, work: Workspace) -> None:
        self.work = work

    def install(self) -> None:
        """Gets .NET 12 with its web tools."""
        self.work.folder.mkdir(parents=True, exist_ok=True)
        self.work.engine_packages.mkdir(exist_ok=True)
        shutil.copy(KIT / "NuGet.config.template", self.work.nuget_config)

        if not (self.work.dotnet / "dotnet.exe").exists():
            name = f"dotnet-sdk-{DOTNET_VERSION}-win-x64.zip"
            archive = self.work.folder / name
            print(f"  Download .NET {DOTNET_VERSION} ...", end="", flush=True)
            urllib.request.urlretrieve(f"{DOTNET_URL}/Sdk/{DOTNET_VERSION}/{name}", archive)
            print(f" {archive.stat().st_size // 1_000_000} MB")
            with urllib.request.urlopen(f"{DOTNET_URL}-checksums/Sdk/{DOTNET_VERSION}/{name}.sha512") as response:
                expected = response.read().decode().split()[0].lower()
            if hashlib.sha512(archive.read_bytes()).hexdigest() != expected:
                archive.unlink()
                raise StepError("The download of .NET is damaged. Start `setup` again.")
            with zipfile.ZipFile(archive) as file:
                file.extractall(self.work.dotnet)
            archive.unlink()

        dotnet = self.work.dotnet / "dotnet.exe"
        env = {**self.work.environment(), "DOTNET_ROOT": str(self.work.dotnet), "DOTNET_MULTILEVEL_LOOKUP": "0"}
        install = [
            dotnet,
            "workload",
            "install",
            "wasm-tools",
            "--skip-manifest-update",
            "--configfile",
            self.work.nuget_config,
        ]
        self.work.run("Install the web tools", install, self.work.folder, env)
        # Emscripten writes into its cache. With a copy its own files stay as they were.
        if not self.work.cache.exists():
            tools = self.work.find(
                self.work.dotnet / "packs", "Microsoft.NET.Runtime.Emscripten.*.Cache.*/*/tools/emscripten/cache"
            )
            shutil.copytree(tools, self.work.cache)
