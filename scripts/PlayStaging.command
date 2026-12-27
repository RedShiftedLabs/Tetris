#!/bin/sh
# Opt in to guest sync for this process only. Keep regular saves and sessions separate.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
export TETRIS_STAGING=1
export TETRIS_ONLINE_URL=https://tetris-online-backend-staging.redshiftedlabs.workers.dev
unset TETRIS_ALLOW_INSECURE_LOOPBACK_HTTP
for build in build-ship build-compact build; do
  app="$root/$build/bundle.noindex/Tetris.app/Contents/MacOS/Tetris"
  # Older builds ignore the staging flag and would use regular credentials.
  if [ -x "$app" ] && LC_ALL=C grep -aq "session.staging.v1" "$app"; then
    exec "$app" "$@"
  fi
done
echo "Build the macOS TetrisApp target before launching staging." >&2
exit 1
