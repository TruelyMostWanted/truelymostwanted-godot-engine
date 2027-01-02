"""Shows a finished page on this computer."""

from __future__ import annotations

import functools
import http.server
import webbrowser
from pathlib import Path

from workspace import StepError


class PageServer(http.server.ThreadingHTTPServer):
    """Takes a port only when it is free. Python would let two servers share one on Windows."""

    allow_reuse_address = False


def serve(site: Path, port: int) -> None:
    """Shows the page on this computer only."""
    if not (site / "index.html").exists():
        raise StepError("This game was not built yet, or its last build failed. Run `game` first.")
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(site))
    try:
        server = PageServer(("127.0.0.1", port), handler)
    except (OSError, OverflowError) as error:
        raise StepError(
            f"The port {port} cannot be used: {error}\n"
            "Does another `serve` still run? End it with Ctrl+C, or write another port: `--port 8126`."
        ) from None
    with server:
        address = f"http://127.0.0.1:{port}/"
        print(f"  {address}   Ctrl+C ends it")
        webbrowser.open(address)
        server.serve_forever()
