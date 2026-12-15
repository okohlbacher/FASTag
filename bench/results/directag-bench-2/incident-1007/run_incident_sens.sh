#!/bin/bash
# dax, 2026-12-15: NOT PREREGISTERED. The frozen analysis (tag prereg/directag-bench-2c) run unchanged on variant copies
# of amend3-1007's records, in which the one counted run that overlapped the Sage incident (A directag T3 t1 rep 3) is
# left out (drop) or has its measurements replaced by those of rep 1 or rep 2 of the same cell (rep1, rep2). Only to
# show whether the incident could change the wording; the published result is the frozen run on the real records.
# Not timed; small tsv files only.
set -u
export TZ=Europe/Berlin
B=/scratch/kohlbach/directag-bench-2
P=$B/prereg-c/bench/results/directag-bench-2
V=/scratch/kohlbach/bench-1.23.1/incident-sens
cd "$P" || exit 2
sha256sum -c --quiet SHA256SUMS || { echo "frozen files do not match SHA256SUMS"; exit 3; }
for v in drop rep1 rep2; do
  [ ! -e $V/out-$v ] || { echo "$V/out-$v exists"; exit 2; }
  rc=0
  nice -n 19 python3 -I summarize.py $V/$v $V/out-$v --release-label fastag-1.23.1 > $V/out-$v.log 2>&1 || rc=$?
  echo "== variant $v: rc $rc, raw.tsv sha256 $(sha256sum < $V/$v/raw.tsv | cut -d' ' -f1)"
  head -3 $V/out-$v/HEADLINE.md | tail -1
  grep -E '^ALL	(1|128)	' $V/out-$v/classes.tsv | cut -f1-9,10-12
  grep -E '^B2 comparisons' $V/out-$v/HEADLINE.md
done
