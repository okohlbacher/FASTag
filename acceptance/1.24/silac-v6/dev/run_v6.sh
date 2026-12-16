#!/bin/bash
# Run a FASTag build on one dev run: run_v6.sh BIN PXD FILE OUTROOT [extra env assignments...]
#   format 5 when FASTAG_LABEL_FORMAT=5 is in the env assignments (v6 build); the frozen v5 binary takes -label_format 4.
#   DEDUP_REF (env, optional): a reference output root; a tags.tsv byte-identical to its copy becomes a hard link to it
#   (lossless; tags.cmp says same or diff).
set -u
BIN=$1; pxd=$2; f=$3; OUTR=$4; shift 4
R=/scratch/kohlbach/w1216-silac-next/pxdroot
o=$OUTR/$pxd/$f; mkdir -p "$o"
[ -f "$o/exit" ] && exit 0
export OPENMS_TMPDIR=$OUTR/.tmp; mkdir -p "$OPENMS_TMPDIR"
export OPENMS_DATA_PATH=/ceph/ibmi/abi/oliver/opt/openms-develop-efc03828-vendor/share/OpenMS
export DOTNET_ROOT=/ceph/ibmi/abi/oliver/opt/dotnet-8
unset FASTAG_SILAC3_SET FASTAG_DIGEST_DIR FASTAG_LABEL_FORMAT
EXTRA=()
case "$BIN" in *silac-v5-0a33b1af*) EXTRA=(-label_format 4); unset OPENMS_DATA_PATH DOTNET_ROOT;; esac
env "$@" nice -n 10 /usr/bin/time -v "$BIN" -in "$R/$pxd/raw/$f" -out "$o/tags.tsv" -label_out "$o/label.tsv" \
  "${EXTRA[@]}" -threads 16 -no_progress > "$o/log.txt" 2> "$o/err.txt"
rc=$?
ref=${DEDUP_REF:-}/$pxd/$f/tags.tsv
if [ -n "${DEDUP_REF:-}" ] && [ -f "$o/tags.tsv" ] && [ -f "$ref" ] && ! [ "$ref" -ef "$o/tags.tsv" ]; then
  if cmp -s "$o/tags.tsv" "$ref"; then ln -f "$ref" "$o/tags.tsv" && echo same > "$o/tags.cmp"; else echo diff > "$o/tags.cmp"; fi
fi
echo $rc > "$o/exit"
