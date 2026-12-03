#!/bin/sh
# Stable desktop entrypoint; persistent data is shared across native releases.
set -eu
AOS_REPO_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
export AOS_DATA_DIR="$AOS_REPO_DIR/.aos"
export PYTHONUTF8=1 PYTHONIOENCODING=utf-8
if [ "${1:-}" = "--diagnostics" ]; then
  shift
  exec python3 "$AOS_REPO_DIR/scripts/diagnose.py" --repo-root "$AOS_REPO_DIR" "$@"
fi
if [ ! -t 0 ] && [ ! -t 2 ] && mkdir -p "$AOS_DATA_DIR/logs"; then
  AOS_LAUNCH_LOG="$AOS_DATA_DIR/logs/launcher.log"
  if [ -f "$AOS_LAUNCH_LOG" ] && AOS_LOG_BYTES=$(wc -c < "$AOS_LAUNCH_LOG") && [ "$AOS_LOG_BYTES" -gt 262144 ]; then
    mv -f "$AOS_LAUNCH_LOG" "$AOS_LAUNCH_LOG.1" || :
  fi
  if ( : >>"$AOS_LAUNCH_LOG" ); then
    exec 2>>"$AOS_LAUNCH_LOG"
    printf '[%s] Player-Start\n' "$(date '+%Y-%m-%d %H:%M:%S %z')" >&2
  fi
fi
exec python3 "$AOS_REPO_DIR/scripts/update.py" --repo-root "$AOS_REPO_DIR" --launch -- "$@"
