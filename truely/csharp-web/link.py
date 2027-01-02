"""usage: link.py <folder for the site> [flags]"""

import os
import shlex
import subprocess
import sys

root = os.path.dirname(os.path.abspath(__file__)).replace("\\", "/") + "/"
site, flags = root + sys.argv[1] + "/", sys.argv[2:]
lines = open(root + "web.log", encoding="utf-8", errors="replace").read().splitlines()
command = [x for x in lines if x.startswith("em++ -o bin") and ".mono.js " in x[:120]][-1]
arguments = [x for x in shlex.split(command.replace("\\", "/"))[1:] if x not in ("-Wl,-s", "-Os")]
arguments[arguments.index("-o") + 1] = site + "raw.js"
os.makedirs(site, exist_ok=True)
with open(root + "link.rsp", "w") as file:
    file.write("\n".join(f'"{x}"' for x in arguments + flags))
em = os.environ["EMSDK_TOOLS"] + "/emscripten/em++.bat"
subprocess.run([em, "@" + root + "link.rsp"], cwd=root + "engine", check=True)
# index.js is the made JavaScript plus the loader of Godot.
loader = root + "engine/bin/godot.web.template_release.wasm32.nothreads.mono.engine.js"
with open(site + "index.js", "w", encoding="utf-8", newline="\n") as file:
    file.write(open(site + "raw.js", encoding="utf-8").read() + "\n" + open(loader, encoding="utf-8").read())
os.replace(site + "raw.wasm", site + "index.wasm")
os.remove(site + "raw.js")
