#!/bin/bash
# directag-bench-2 staging (PREREG.md section 4). Runs on `data` (IBMI; has 7z and /ceph), writes the inputs to
# $S/in, then copies them to dax node-local NVMe ($B/in). Untimed: nothing here is a measurement.
#   usage: stage2.sh runs.tsv
# Every converter is pinned by sha256 below; a mismatch stops the script.
set -euo pipefail
RUNS=$(readlink -f "$1")
S=${S:-/scratch/kohlbach/directag-bench-2-stage}        # on data
B=${B:-/scratch/kohlbach/directag-bench-2}              # on dax
FCD=/ceph/ibmi/abi/oliver/opt/openms-develop-70cebcd144-vendor
FC_SHA=248f45f323057474767ca3f102bfe166b743e636a070170c27243ef514e5001a
AT=/ceph/ibmi/abi/oliver/jpr-bench/envs/alphatims/bin/alphatims      # AlphaTims 1.1.1
FB=/ceph/ibmi/abi/oliver/jpr-bench/envs/py/bin/fastag-bench          # mgf-filter (bench/fastag-bench in this repo)
mkdir -p $S/in $S/tmp $S/logs
echo "$FC_SHA  $FCD/bin/FileConverter" | sha256sum -c - > $S/logs/fileconverter.sha256.check
"$AT" --version > $S/logs/alphatims.version 2>&1 || true
echo "stage start $(date -Is)" > $S/STATUS
tail -n +2 "$RUNS" | while IFS=$'\t' read -r id class tier acc dep route src mz tol inst note; do
  out=$S/in/$id.mgf
  [ -s $out ] && { echo "$id exists" >> $S/STATUS; continue; }
  case $route in
    fc-mgf)
      LD_LIBRARY_PATH=$FCD/lib nice -n 10 $FCD/bin/FileConverter -in "$src" -out $out.part -out_type mgf -no_progress \
        -threads 8 > $S/logs/$id.fileconverter.log 2>&1
      mv $out.part $out
      [ "$mz" = same ] && cp "$src" $S/in/$id.mzML ;;
    alphatims-mgf)
      d=$S/tmp/$id; rm -rf $d; mkdir -p $d
      case $src in
        *.zip) unzip -q "$src" -x '__MACOSX/*' -d $d ;;
        *.7z)  7z x -o$d "$src" > $S/logs/$id.7z.log ;;
      esac
      dd=$(find $d -maxdepth 2 -type d -name '*.d' | head -1)
      ( cd $d && nice -n 10 "$AT" export mgf "$dd" --output_folder $d --centroiding_window 5 \
          --keep_n_most_abundant_peaks -1 --threads 32 --log_file $S/logs/$id.alphatims.log --disable_log_stream )
      raw=$(ls $d/*.mgf | head -1)
      "$FB" mgf-filter "$raw" $out > $S/logs/$id.mgf-filter.log 2>&1
      rm -rf $d ;;
    deposited-mgf)
      cp "$src" $out ;;
    *) echo "unknown route $route" >&2; exit 2 ;;
  esac
  echo "$id done $(date -Is)" >> $S/STATUS
done
# input table: id, file, bytes, sha256, spectra (MGF blocks; for mzML the MS2 count of the index-free scan)
( cd $S/in && sha256sum * > $S/inputs.sha256 )
{
  echo -e "file\tbytes\tmgf_blocks"
  for f in $S/in/*; do
    n=-; case $f in *.mgf) n=$(grep -c '^BEGIN IONS' $f);; esac
    echo -e "$(basename $f)\t$(stat -c %s $f)\t$n"
  done
} > $S/inputs.tsv
echo "copy to dax $(date -Is)" >> $S/STATUS
ssh dax "mkdir -p $B/in"
rsync -a $S/in/ dax:$B/in/
rsync -a $S/inputs.sha256 $S/inputs.tsv $S/logs dax:$B/
ssh dax "cd $B/in && sha256sum -c ../inputs.sha256" > $S/logs/dax-copy.sha256.check
echo "stage DONE $(date -Is)" >> $S/STATUS
touch $S/DONE
