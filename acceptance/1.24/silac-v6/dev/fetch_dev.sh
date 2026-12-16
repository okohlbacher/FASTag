#!/bin/bash
# silac-next (2026-12-16): refetch the used-up SILAC held-out sets (v3, v4, v5; development data now) into a private
# pxd root on dax scratch (the group mirror's Ceph quota is tight). Runs only (the truth tables exist). Tiers in order:
# A = v5 PXDs with the v5 false calls and recall misses, B = rest of v5, C = v4, D = v3. Tier X (v5 timsTOF label-free
# runs that FASTag refused in v5: dia-PASEF, unreadable .d.zip) is not fetched.
#   fetch_dev.sh TIERS_TSV ROOT LISTDIR
set -u
T=$1; ROOT=$2; LD=$3
P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
mkdir -p "$LD"
one() {
  pxd=$1; L="$LD/$pxd.txt"
  awk -F'\t' -v p="$pxd" '$3 == p { print $6 }' "$T" > "$L"
  for m in ftp https; do
    "$P" --root "$ROOT" get "$pxd" --file-list "$L" --method $m > "$LD/$pxd.get.$m" 2>&1 && break
  done
  n=$(while read -r f; do [ -f "$ROOT/$pxd/raw/$f" ] && echo x; done < "$L" | wc -l)
  echo "$(date +%H:%M:%S) $pxd $n/$(wc -l < "$L")" >> "$LD/progress.txt"
}
export -f one; export T ROOT LD P
awk -F'\t' '$1 != "X" { print $1 "\t" $3 }' "$T" | awk '!s[$0]++' | sort -s -k1,1 | cut -f2 | awk '!s[$0]++' \
  | xargs -P 6 -I{} bash -c 'one {}'
touch "$LD/FETCH_DONE"
