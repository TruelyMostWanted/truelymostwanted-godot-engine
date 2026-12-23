"""Generates core/truely_version.gen.h from truely/version.txt (the version of the truely-godot-engine fork).

The fork keeps its own SemVer number in truely/version.txt instead of version.py, so syncing with
Godot never conflicts. The Godot version (version.py) stays the base version of the engine.
"""

import os
import re
import sys

import methods
from misc.utility.color import print_error

TRUELY_VERSION_FILE = methods.base_folder / "truely" / "version.txt"


def get_truely_version_info() -> dict[str, int]:
    """Reads truely/version.txt (one line "MAJOR.MINOR.PATCH") and stops the build if it is invalid."""
    try:
        text = TRUELY_VERSION_FILE.read_text(encoding="utf-8").strip()
    except OSError as err:
        print_error(f"Cannot read the Truely version file {TRUELY_VERSION_FILE}: {err}")
        sys.exit(255)

    match = re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", text)
    if match is None:
        print_error(
            f'Invalid Truely version "{text}" in {TRUELY_VERSION_FILE}, expected "MAJOR.MINOR.PATCH" (e.g. 0.1.0).'
        )
        sys.exit(255)

    return {
        "major": int(match.group(1)),
        "minor": int(match.group(2)),
        "patch": int(match.group(3)),
    }


def get_truely_version_stage() -> str:
    """The stage of this build from TRUELY_STAGE: Dev<N>, Beta<N>, RC<N> or Stable. Without it the build has none.

    Only the workflows on GitHub Actions set it, so a local build never looks like a published one.
    """
    stage = os.getenv("TRUELY_STAGE", "")
    if not stage:
        return ""
    if re.fullmatch(r"(Dev|Beta|RC)[1-9][0-9]*|Stable", stage) is None:
        print_error(f'Invalid TRUELY_STAGE "{stage}", expected Dev<N>, Beta<N>, RC<N> or Stable.')
        sys.exit(255)
    if os.getenv("GITHUB_ACTIONS") != "true":
        print_error(f'TRUELY_STAGE "{stage}" is only for builds on GitHub Actions. Unset it for a local build.')
        sys.exit(255)
    return stage


def truely_version_stage_builder(target, source, env):
    with methods.generated_wrapper(str(target[0])) as file:
        file.write(f'#define TRUELY_VERSION_STAGE "{source[0].read()}"\n')


def truely_version_builder(target, source, env):
    with methods.generated_wrapper(str(target[0])) as file:
        file.write(
            """\
#define TRUELY_VERSION_MAJOR {major}
#define TRUELY_VERSION_MINOR {minor}
#define TRUELY_VERSION_PATCH {patch}
""".format(**source[0].read())
        )
