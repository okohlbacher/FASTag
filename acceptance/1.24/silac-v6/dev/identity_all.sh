#!/bin/bash
# silac-next: every output FASTag writes, main (build-main) vs the v6 build without FASTAG_LABEL_FORMAT, on a sample of
# dev runs, in three passes: (a) the default tagging with every output but -species_out and the search hand-off;
# (b) -extension 2 with -species_out and -alkylation_out (the species index needs tags of 7 residues); (c) the hand-off
# (-shortlist_out, -fasta_out, -search_config_out) at -tag_length 4 -extension 6 (placements need 8 residues; exit 13
# when the shortlist is empty).
# Each build runs in its own directory
# with relative output names; every file is compared byte for byte (stdout/stderr with times, memory, free space and
# the build path masked; the idXML with its run date masked).
#   identity_all.sh BUILD OUTROOT PXD/FILE...        e.g. identity_all.sh build2 idall PXD066402/x.raw ...
set -u
W=/scratch/kohlbach/w1216-silac-next; R=$W/pxdroot; B=$1; O=$W/$2; shift 2
export OPENMS_DATA_PATH=/ceph/ibmi/abi/oliver/opt/openms-develop-efc03828-vendor/share/OpenMS
export DOTNET_ROOT=/ceph/ibmi/abi/oliver/opt/dotnet-8 OPENMS_TMPDIR=$O/.tmp
unset FASTAG_SILAC3_SET FASTAG_DIGEST_DIR FASTAG_LABEL_FORMAT FASTAG_SILAC3_DUMP FASTAG_SILAC4_FEATURES
mkdir -p "$OPENMS_TMPDIR"
# the human FASTA shipped for -alkylation_proteome (gunzipped once) and the 1.22.0 release's taxonomy index
[ -s "$O/human.fasta" ] || gunzip -c "$W/src2/data/alkylation/human.fasta.gz" > "$O/human.fasta"
TAXDIR=/ceph/ibmi/abi/oliver/opt/fastag-1.22.0/FASTag/share-FASTag-taxonomy
OUTS_a=(-out tags.tsv -label_out label.tsv -digest_out digest.tsv -qc_out qc.tsv -recon_out recon.tsv
        -recon_fasta "$O/human.fasta" -recon_id_out recon.idXML -delta_out delta.tsv -delta_counts_out delta_counts.tsv
        -delta_spectra_out delta_spectra.tsv -massgap_out massgap.tsv -glyco_out glyco.tsv -census_out census.tsv
        -census_summary_out census_summary.tsv -alkylation_out alkylation.tsv -params_out params.ini
        -check_header_charge warn -check_header_out check_header.tsv)
OUTS_b=(-extension 2 -out tags.tsv -label_out label.tsv -digest_out digest.tsv -species_out species.tsv
        -alkylation_out alkylation.tsv -params_out params.ini)
OUTS_c=(-tag_length 4 -extension 6 -out tags.tsv -recon_fasta "$O/human.fasta" -shortlist_out shortlist.tsv
        -fasta_out shortlist.fasta -shortlist_force -search_config_out search.json -params_out params.ini)
mask() { sed -E -e 's/[0-9]+(\.[0-9]+)? s\b/T s/g' -e 's/[0-9]+:[0-9]+ m\b/T m/g' -e 's/^FASTag took .*/FASTag took T/' -e 's/Peak Memory Usage: [0-9]+ MB/Peak Memory Usage: M MB/' \
  -e 's/[0-9.]+ [KMGT]B free before/F free before/' -e 's#/build[-a-z0-9]*/#/BUILD/#g' -e 's#'"$O"'/(main|test)/#OUT/#g' "$1"; }
files=0; diffs=0
for pf in "$@"; do
  for pass in a b c; do
    for side in main:build-main test:$B; do
      name=${side%%:*}; d=$O/$name/$pass/$pf; mkdir -p "$d"
      [ -f "$d/exit" ] && continue
      case $pass in a) opts=("${OUTS_a[@]}");; b) opts=("${OUTS_b[@]}");; c) opts=("${OUTS_c[@]}");; esac
      ( cd "$d" && FASTAG_TAXONOMY_DIR=$TAXDIR nice -n 10 "$W/${side#*:}/FASTag" -in "$R/${pf%%/*}/raw/${pf#*/}" "${opts[@]}" \
          -threads 16 -no_progress > stdout.txt 2> stderr.txt; echo $? > exit )
    done
    a=$O/main/$pass/$pf; b=$O/test/$pass/$pf
    for f in $( (cd "$a" && ls; cd "$b" && ls) | sort -u); do
      files=$((files + 1))
      case $f in
        stdout.txt|stderr.txt) cmp -s <(mask "$a/$f") <(mask "$b/$f") || { diffs=$((diffs + 1)); echo "DIFF $pass $pf $f (masked)"; };;
        *.idXML) cmp -s <(sed -E 's/ date="[^"]*"/ date="D"/' "$a/$f") <(sed -E 's/ date="[^"]*"/ date="D"/' "$b/$f") ||
                   { diffs=$((diffs + 1)); echo "DIFF $pass $pf $f (run date masked)"; };;
        *) cmp -s "$a/$f" "$b/$f" || { diffs=$((diffs + 1)); echo "DIFF $pass $pf $f"; };;
      esac
    done
    echo "$pass $pf: $(ls "$a" | wc -l) files ($(ls "$a" | tr '\n' ' ')), exit $(cat "$a/exit")/$(cat "$b/exit")"
  done
done
echo "runs $#; files compared $files; differing $diffs"
