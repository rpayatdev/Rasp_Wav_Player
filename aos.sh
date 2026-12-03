#!/bin/sh
# Stable desktop entrypoint; persistent data is shared across native releases.
set -eu
AOS_REPO_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
export AOS_DATA_DIR="$AOS_REPO_DIR/.aos"
if [ "${1:-}" = "--diagnostics" ]; then
  shift
  exec python3 "$AOS_REPO_DIR/scripts/diagnose.py" --repo-root "$AOS_REPO_DIR" "$@"
fi
exec python3 "$AOS_REPO_DIR/scripts/update.py" --repo-root "$AOS_REPO_DIR" --launch -- "$@"
