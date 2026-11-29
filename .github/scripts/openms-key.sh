#!/usr/bin/env bash
# openms-key.sh: the OpenMS cache key of a build job, BASE-recipe<h>-v2, where
# <h> is the first 16 hex digits of the sha256 of the build recipe RECIPE
# (CRs dropped). legacy= is BASE-v1, the key of the installs cached before the
# recipe moved into its script, but only while the recipe is the one they
# were built by (its hash below); otherwise it is empty and nothing older
# restores. Env: BASE, RECIPE, GITHUB_OUTPUT.
set -euo pipefail
OUT="${GITHUB_OUTPUT:-/dev/stdout}"
h=$(tr -d '\r' < "$RECIPE" | { if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi; } | cut -c1-16)
legacy=
case "$(basename "$RECIPE"):$h" in
  # The recipes as they were in the workflows until 1.16.4.
  build-openms.sh:e4a6b59ad6d6446f | build-openms-windows.sh:02a76a97d34b1411) legacy="$BASE-v1" ;;
esac
{ echo "key=$BASE-recipe$h-v2"; echo "legacy=$legacy"; echo "recipe=$h"; } | tee -a "$OUT"
