#!/usr/bin/env bash
# The inputs of the manual's screenshots (gui/e2e-real/manual-shots.spec.ts,
# gui-matrix.yml jobs screens-linux and screens-macos): the example run with
# its FASTA (examples/) and PXD000001's mzML (doc/TUTORIAL.md, Part 2),
# downloaded from PRIDE into CACHE unless it is there, checked by its sha256,
# all linked or copied into OUT.
#
#   bash tools/manual-shots-data.sh CACHE OUT
set -euo pipefail
CACHE=${1:?cache folder}
OUT=${2:?output folder}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
NAME=TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML
URL=https://ftp.pride.ebi.ac.uk/pride/data/archive/2012/03/PXD000001/$NAME
SHA=038dd84702b01463b1aadfae09cecc4176f319376ff85e9dba883cdc3208fa67
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

mkdir -p "$CACHE" "$OUT"
CACHE=$(cd "$CACHE" && pwd)
if [ ! -f "$CACHE/$NAME" ] || [ "$(sha "$CACHE/$NAME")" != "$SHA" ]; then
  rm -f "$CACHE/$NAME"
  echo "downloading $NAME (450 MB) from PRIDE"
  curl -fsSL --retry 5 --retry-all-errors --connect-timeout 30 -o "$CACHE/$NAME.part" "$URL"
  mv "$CACHE/$NAME.part" "$CACHE/$NAME"
fi
have=$(sha "$CACHE/$NAME")
[ "$have" = "$SHA" ] || { echo "::error::$NAME has sha256 $have, not $SHA" >&2; exit 1; }
cp "$ROOT/examples/Ecoli_MS2_small.mzML" "$ROOT/examples/Ecoli_MS2_small.fasta" "$OUT/"
ln -sf "$CACHE/$NAME" "$OUT/$NAME"
ls -lL "$OUT"
