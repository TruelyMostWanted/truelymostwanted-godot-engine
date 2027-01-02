"""Gets .NET 12 with its web tools."""

from __future__ import annotations

import hashlib
import platform
import shutil
import sys
import tarfile
import urllib.request
import zipfile

from workspace import PROGRAM, SHARED, WEB_BUILD, WINDOWS, StepError, Workspace

# .NET 12 is an alpha version. Another one brings another Emscripten, so both are tried together.
DOTNET_VERSION = WEB_BUILD["dotnet_version"]


class DotNetInstaller:
    def __init__(self, work: Workspace) -> None:
        self.work = work

    def install(self) -> None:
        """Gets .NET 12 with its web tools."""
        self.work.folder.mkdir(parents=True, exist_ok=True)
        self.work.engine_packages.mkdir(exist_ok=True)
        shutil.copy(SHARED / "NuGet.config.template", self.work.nuget_config)

        dotnet = self.work.dotnet / f"dotnet{PROGRAM}"
        if not dotnet.exists():
            system = {"win32": "win", "darwin": "osx"}.get(sys.platform, "linux")
            processor = "arm64" if platform.machine().lower() in ("arm64", "aarch64") else "x64"
            name = f"dotnet-sdk-{DOTNET_VERSION}-{system}-{processor}.{'zip' if WINDOWS else 'tar.gz'}"
            archive = self.work.folder / name
            print(f"  Download .NET {DOTNET_VERSION} ...", end="", flush=True)
            urllib.request.urlretrieve(f"{WEB_BUILD['dotnet_url']}/Sdk/{DOTNET_VERSION}/{name}", archive)
            print(f" {archive.stat().st_size // 1_000_000} MB")
            checksum = f"{WEB_BUILD['dotnet_checksum_url']}/Sdk/{DOTNET_VERSION}/{name}.sha512"
            with urllib.request.urlopen(checksum) as response:
                expected = response.read().decode().split()[0].lower()
            if hashlib.sha512(archive.read_bytes()).hexdigest() != expected:
                archive.unlink()
                raise StepError("The download of .NET is damaged. Start `setup` again.")
            if WINDOWS:
                with zipfile.ZipFile(archive) as file:
                    file.extractall(self.work.dotnet)
            else:
                with tarfile.open(archive) as file:
                    file.extractall(self.work.dotnet, filter="tar")
            archive.unlink()

        env = {**self.work.environment(), "DOTNET_ROOT": str(self.work.dotnet), "DOTNET_MULTILEVEL_LOOKUP": "0"}
        install = [
            dotnet,
            "workload",
            "install",
            WEB_BUILD["workload"],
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
