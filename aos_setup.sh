#!/bin/sh
set -eu
AOS_REPO_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
exec python3 "$AOS_REPO_DIR/scripts/update.py" --repo-root "$AOS_REPO_DIR" "$@"
