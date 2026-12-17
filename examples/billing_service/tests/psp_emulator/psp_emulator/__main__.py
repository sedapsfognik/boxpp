"""python -m psp_emulator <settings.json>"""

from __future__ import annotations

import logging
import sys

from aiohttp import web

from .app import build
from .config import load


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: python -m psp_emulator <settings.json>", file=sys.stderr)
        return 1
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    logging.getLogger("aiohttp.access").setLevel(logging.WARNING)
    settings = load(sys.argv[1])
    web.run_app(build(settings), port=settings.port, access_log=None, print=None)
    return 0


if __name__ == "__main__":
    sys.exit(main())
