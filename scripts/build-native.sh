#!/bin/sh
set -eu
AOS_REPO_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
exec python3 - "$AOS_REPO_DIR" "$@" <<'PY'
from pathlib import Path
import subprocess
import sys
root = Path(sys.argv[1])
sys.path.insert(0, str(root / 'scripts'))
from platform_deps import build_environment
env = build_environment()
subprocess.run(['cmake', '-S', str(root), '-B', str(root / 'build'), '-DCMAKE_BUILD_TYPE=Debug'] + sys.argv[2:], env=env, check=True)
subprocess.run(['cmake', '--build', str(root / 'build'), '--parallel', '2'], env=env, check=True)
subprocess.run(['ctest', '--test-dir', str(root / 'build'), '--output-on-failure'], env=env, check=True)
PY
