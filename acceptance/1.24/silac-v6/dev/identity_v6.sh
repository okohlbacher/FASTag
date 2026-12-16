#!/bin/bash
# silac-next: two output roots compared run by run: exit, label.tsv and tags.tsv byte for byte; log.txt (stdout) and
# err.txt (stderr) with output paths, times, memory, free space and the /usr/bin/time block masked.
#   identity_v6.sh REF_ROOT TEST_ROOT [label_prefix]     e.g. identity_v6.sh ev/main ev2/off > logs/identity2.txt
# label_prefix: label.tsv of REF must be a byte prefix of TEST's (FASTAG_LABEL_FORMAT=5 appends rows), not equal.
set -u
REF=$1; TST=$2; MODE=${3:-equal}
mask() { [ -f "$1" ] || { echo "<missing>"; return; }
  sed -E -e 's#/ev[0-9]*/[A-Za-z0-9_]+/#/EV/V/#g' -e 's#/build[-a-z0-9]*/FASTag#/BUILD/FASTag#g' \
    -e 's/[0-9]+(\.[0-9]+)? s\b/T s/g' -e 's/[0-9]+:[0-9]+ m\b/T m/g' -e 's/^FASTag took .*/FASTag took T/' -e 's/Peak Memory Usage: [0-9]+ MB/Peak Memory Usage: M MB/' \
    -e 's/[0-9.]+ [KMGT]B free before/F free before/' -e '/^\t/d' "$1"; }
same() { [ -f "$1" ] && [ -f "$2" ] && { [ "$1" -ef "$2" ] || cmp -s "$1" "$2"; }; }
prefix() { [ -f "$1" ] && [ -f "$2" ] && cmp -s "$1" <(head -c "$(stat -c %s "$1")" "$2"); }
n=0; nf=0; ex=0; lab=0; tag=0; lo=0; er=0
for o in "$REF"/*/*/; do
  r=${o#"$REF"/}; r=${r%/}; t=$TST/$r; n=$((n + 1))
  same "$o/exit" "$t/exit" || { ex=$((ex + 1)); echo "DIFF $r exit"; }
  if [ "$(cat "$o/exit" 2>/dev/null)" != 0 ]; then nf=$((nf + 1)); echo "REFUSED $r exit $(cat "$o/exit") / $(cat "$t/exit" 2>/dev/null)"; continue; fi
  if [ "$MODE" = label_prefix ]; then prefix "$o/label.tsv" "$t/label.tsv" || { lab=$((lab + 1)); echo "DIFF $r label.tsv (prefix)"; }
  else same "$o/label.tsv" "$t/label.tsv" || { lab=$((lab + 1)); echo "DIFF $r label.tsv"; }; fi
  same "$o/tags.tsv" "$t/tags.tsv" || { tag=$((tag + 1)); echo "DIFF $r tags.tsv"; }
  [ "$MODE" = label_prefix ] && continue  # the variable adds lines to stdout and stderr (SILAC MS1 pairs)
  cmp -s <(mask "$o/log.txt") <(mask "$t/log.txt") || { lo=$((lo + 1)); echo "DIFF $r log.txt (masked)"; }
  cmp -s <(mask "$o/err.txt") <(mask "$t/err.txt") || { er=$((er + 1)); echo "DIFF $r err.txt (masked)"; }
done
echo "runs $n (refused by REF: $nf); differing: exit $ex; of the $((n - nf)) others: label.tsv $lab ($MODE), tags.tsv $tag, log.txt $lo, err.txt $er"
