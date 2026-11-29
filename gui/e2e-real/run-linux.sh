#!/usr/bin/env bash
# The visibility specs (visibility.test.mjs) on Linux: the app (debug build)
# runs the real CLI named by FASTAG_BIN. Usage:
#
#   FASTAG_BIN=<portable CLI>/FASTag dbus-run-session -- xvfb-run -a bash e2e-real/run-linux.sh
#
# FASTAG_APP names the app (default: the debug build); tauri-driver and
# WebKitWebDriver must be on PATH. The app's settings and history go to a
# throwaway XDG folder, so a run starts like a fresh install. E2E_SPECIES=1
# when the CLI has the taxonomy index beside it.
set -euo pipefail
GUI=$(cd "$(dirname "$0")/.." && pwd)
REPO=$(cd "$GUI/.." && pwd)
export FASTAG_APP=${FASTAG_APP:-$GUI/src-tauri/target/debug/fastag}
export E2E_OUT=${E2E_OUT:-$GUI/e2e-real/results}
export E2E_MZML=${E2E_MZML:-$REPO/test/fixtures/Ecoli_MS2_small.mzML}
export E2E_FASTA=${E2E_FASTA:-$REPO/test/fixtures/Ecoli_shortlist.fasta}
export E2E_REFUSED=${E2E_REFUSED:-$REPO/test/fixtures/dia_like.mzML}
: "${FASTAG_BIN:?FASTAG_BIN must name the real CLI}"
XDG=$(mktemp -d)
export XDG_DATA_HOME=$XDG/data XDG_CONFIG_HOME=$XDG/config XDG_CACHE_HOME=$XDG/cache
export LIBGL_ALWAYS_SOFTWARE=1 WEBKIT_DISABLE_COMPOSITING_MODE=1
[ -x "$FASTAG_APP" ] || { echo "run-linux.sh: no app at $FASTAG_APP" >&2; exit 2; }
command -v tauri-driver >/dev/null || { echo "run-linux.sh: tauri-driver is not on PATH" >&2; exit 2; }
command -v WebKitWebDriver >/dev/null || { echo "run-linux.sh: WebKitWebDriver is not on PATH (apt: webkit2gtk-driver)" >&2; exit 2; }
mkdir -p "$E2E_OUT"
tauri-driver --port 4444 > "$E2E_OUT/tauri-driver.log" 2>&1 &
DRIVER=$!
# The app is stopped by its own path only (the debug build or FASTAG_APP).
trap 'kill $DRIVER 2>/dev/null || true; pkill -f -- "^$FASTAG_APP" 2>/dev/null || true; rm -rf "$XDG"' EXIT
ready=0
for _ in $(seq 1 100); do
  kill -0 $DRIVER 2>/dev/null || { cat "$E2E_OUT/tauri-driver.log"; exit 1; }
  curl -fsS http://127.0.0.1:4444/status >/dev/null 2>&1 && { ready=1; break; }
  sleep 0.2
done
# Ours, and up: another driver on the port would answer for a dead one.
[ "$ready" = 1 ] && kill -0 $DRIVER 2>/dev/null || { echo "run-linux.sh: tauri-driver did not come up on :4444" >&2; cat "$E2E_OUT/tauri-driver.log"; exit 1; }
cd "$GUI"
node --test --test-concurrency=1 --test-reporter=spec e2e-real/visibility.test.mjs
