#!/bin/bash
# PREREG-silac-v5: fetch the frozen held-out files through the group's PRIDE mirror (pxd-mirror, `pxd`), then stage
# them to node scratch. Run on an IBMI node with Ceph (dax), AFTER the freeze.
#   fetch_v5.sh MANIFEST DEST [ROLE]      ROLE: run, search or both (default both)
# `pxd get` downloads only the named files (Globus, then FTP, then HTTPS) and checks each against PRIDE's MD5 and
# size; `pxd stage` copies them to DEST/<PXD>/ (node-local scratch). DEST/fetch-log.tsv: pxd, file, role, listed
# size, staged size, sha256, status (ok: the staged size equals the frozen manifest's size).
set -u
MAN=$1; DEST=$2; ROLE=${3:-both}
P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
mkdir -p "$DEST/.lists"
awk -F'\t' -v r="$ROLE" 'NR > 1 && (r == "both" || $4 == r) { print $1 "\t" $5 }' "$MAN" > "$DEST/.lists/all.tsv"
for pxd in $(cut -f1 "$DEST/.lists/all.tsv" | sort -u); do
  awk -F'\t' -v p="$pxd" '$1 == p { print $2 }' "$DEST/.lists/all.tsv" > "$DEST/.lists/$pxd.txt"
  echo "== $pxd $(wc -l < "$DEST/.lists/$pxd.txt") files $(date)"
  "$P" get "$pxd" --file-list "$DEST/.lists/$pxd.txt" || echo "get $pxd: exit $? (rerun to resume)"
  mkdir -p "$DEST/$pxd"
  "$P" stage "$pxd" --file-list "$DEST/.lists/$pxd.txt" --to "$DEST/$pxd" || echo "stage $pxd: exit $?"
done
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
