"""Compile the two UNO sketches and the standalone examples without uploading."""

import argparse
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
BOARD = "arduino:avr:uno"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", default="arduino-cli", help="path to arduino-cli")
    parser.add_argument("--config-file", type=Path, help="optional CLI configuration")
    parser.add_argument("--firmware-only", action="store_true", help="skip standalone examples")
    args = parser.parse_args()
    command = [args.cli, "compile", "--fqbn", BOARD]
    if args.config_file:
        command.extend(["--config-file", str(args.config_file.resolve())])

    groups = ["firmware"] if args.firmware_only else ["firmware", "examples"]
    folders = []
    for group in groups:
        sketches = sorted((ROOT / group).glob("*/*.ino"))
        if not sketches:
            parser.error(f"No sketches found in {group}/")
        for sketch in sketches:
            if sketch.stem != sketch.parent.name:
                parser.error(f"Sketch must match its directory name: {sketch}")
            folders.append(sketch.parent)

    failed = []
    for folder in folders:
        name = folder.relative_to(ROOT).as_posix()
        print(f"\n==> {name}", flush=True)
        try:
            result = subprocess.run([*command, str(folder)], check=False)
        except OSError as exc:
            print(f"Cannot start {args.cli}: {exc}. Check PATH or use --cli.", file=sys.stderr)
            return 2
        if result.returncode:
            failed.append(name)

    print(f"\n{len(folders) - len(failed)}/{len(folders)} compiled for {BOARD}")
    if failed:
        print("Failed: " + ", ".join(failed), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
