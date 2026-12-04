#!/bin/bash
# PREREG-silac-v5, deviation D1 (after the freeze, before any data was read): fetch_v5.sh with a private pxd root.
# The group mirror's Ceph quota realm had 93 GB free (pxd: "capacity ... need ... + 50 GB margin"), too little for the
# 260 GB held-out set. Same pxd tool, same named files, same PRIDE MD5/size checks; the root is node scratch on dax
# (ROOT below) and the method FTP then HTTPS (the group's Globus endpoint serves only the group mirror). A data set
# already complete in the group mirror (PXD066763, published from a Globus task of the first attempt) is staged from
# there. Six data sets at a time.
#   fetch_v5_d1.sh MANIFEST DEST ROOT
set -u
MAN=$1; DEST=$2; ROOT=$3
P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
mkdir -p "$DEST/.lists" "$ROOT"
awk -F'\t' 'NR > 1 { print $1 "\t" $5 }' "$MAN" > "$DEST/.lists/all.tsv"
one() {
  pxd=$1; L="$DEST/.lists/$pxd.txt"
  awk -F'\t' -v p="$pxd" '$1 == p { print $2 }' "$DEST/.lists/all.tsv" > "$L"
  mkdir -p "$DEST/$pxd"
  if "$P" query "$pxd" --files > "$DEST/.lists/$pxd.group" 2>&1 && \
     [ "$(grep -cFf "$L" "$DEST/.lists/$pxd.group")" -ge "$(wc -l < "$L")" ] && \
     "$P" stage "$pxd" --file-list "$L" --to "$DEST/$pxd" > "$DEST/.lists/$pxd.stage" 2>&1; then
    echo "$pxd staged from the group mirror"; return
  fi
  for m in ftp https; do
    "$P" --root "$ROOT" get "$pxd" --file-list "$L" --method $m > "$DEST/.lists/$pxd.get.$m" 2>&1 && break
  done
  "$P" --root "$ROOT" stage "$pxd" --file-list "$L" --to "$DEST/$pxd" > "$DEST/.lists/$pxd.stage" 2>&1
  echo "$pxd get/stage exit $?"
}
export -f one; export DEST ROOT P
cut -f1 "$DEST/.lists/all.tsv" | sort -u | xargs -P 6 -I{} bash -c 'one {}'
{ while IFS=$'\t' read -r pxd f; do
    want=$(awk -F'\t' -v p="$pxd" -v n="$f" '$1 == p && $5 == n { print $6 }' "$MAN")
    role=$(awk -F'\t' -v p="$pxd" -v n="$f" '$1 == p && $5 == n { print $4 }' "$MAN")
    if [ -f "$DEST/$pxd/$f" ]; then
      got=$(stat -c %s "$DEST/$pxd/$f"); sha=$(sha256sum "$DEST/$pxd/$f" | cut -d' ' -f1)
      st=$([ "$got" = "$want" ] && echo ok || echo size_mismatch)
    else got=0; sha=-; st=missing; fi
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$pxd" "$f" "$role" "$want" "$got" "$sha" "$st"
  done < "$DEST/.lists/all.tsv"; } > "$DEST/fetch-log.tsv"
awk -F'\t' '{ n[$7]++ } END { for (k in n) print k, n[k] }' "$DEST/fetch-log.tsv"
touch "$DEST/FETCH_DONE"
