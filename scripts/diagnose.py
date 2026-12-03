#!/usr/bin/env python3
"""Export bounded logs and hardware diagnostics without changing the playlist."""
import argparse
import datetime
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    root = args.repo_root.resolve()
    state = root / ".aos"
    report = args.output or root / ("aos-diagnose-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S") + ".zip")
    binary = state / "current/bin/aos-player"
    if not binary.is_file():
        binary = root / "build/aos-player"
    with tempfile.TemporaryDirectory(prefix="aos-diagnostics-") as temporary:
        hardware = Path(temporary) / "hardware.json"
        env = os.environ.copy()
        env.update(AOS_DATA_DIR=str(state), QT_QPA_PLATFORM="offscreen")
        if binary.is_file():
            try:
                result = subprocess.run([str(binary), "--diagnostics", str(hardware)], env=env, capture_output=True, timeout=30)
                if result.returncode:
                    hardware.write_text(json.dumps({"error": result.stderr.decode("utf-8", errors="replace")}))
            except (OSError, subprocess.TimeoutExpired) as error:
                hardware.write_text(json.dumps({"error": str(error)}))
        else:
            hardware.write_text(json.dumps({"error": "Kein natives Programm vorhanden."}))
        with zipfile.ZipFile(report, "w", zipfile.ZIP_DEFLATED) as archive:
            if hardware.exists():
                archive.write(hardware, "hardware.json")
            manifest = state / "current/release.json"
            if manifest.is_file():
                archive.write(manifest, "release.json")
            for directory, label in ((state / "logs", "native"), (root / "logs", "browser")):
                if directory.is_dir():
                    for file in sorted(directory.glob("*.log*")):
                        if file.is_file() and not file.is_symlink():
                            with file.open("rb") as stream:
                                stream.seek(max(0, file.stat().st_size - 2 * 1024 * 1024))
                                archive.writestr(label + "/" + file.name, stream.read(2 * 1024 * 1024))
    print("Diagnosepaket:", report)
    print("Enthält lokale Dateipfade und Geräteangaben; vor Weitergabe prüfen.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
