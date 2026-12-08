#!/bin/bash
# directag-bench-2 staging (PREREG.md section 4). Runs on `data` (IBMI; has 7z and /ceph), writes the inputs to
# $S/in, then copies exactly the planned set to dax node-local NVMe ($B/in). Untimed: nothing here is a measurement.
#   usage: stage2.sh runs.tsv
# Every output is written to a .part path, checked, then renamed; a run is done only when $S/done/<id> exists, so an
# interrupted conversion is redone, never resumed from a partial file.
set -euo pipefail
RUNS=$(readlink -f "$1")
S=${S:-/scratch/kohlbach/directag-bench-2-stage}        # on data
B=${B:-/scratch/kohlbach/directag-bench-2}              # on dax
FCD=/ceph/ibmi/abi/oliver/opt/openms-develop-70cebcd144-vendor
FC_SHA=248f45f323057474767ca3f102bfe166b743e636a070170c27243ef514e5001a
AT=/ceph/ibmi/abi/oliver/jpr-bench/envs/alphatims/bin/alphatims      # AlphaTims 1.1.1
FB=/ceph/ibmi/abi/oliver/jpr-bench/envs/py/bin/fastag-bench          # mgf-filter (bench/fastag-bench in this repo)
mkdir -p $S/in $S/tmp $S/logs $S/done
echo "$FC_SHA  $FCD/bin/FileConverter" | sha256sum -c - > $S/logs/fileconverter.sha256.check
# provenance of the other converters: version, package files, the filter's source
"$AT" --version > $S/logs/alphatims.version 2>&1
/ceph/ibmi/abi/oliver/jpr-bench/envs/alphatims/bin/python -m pip freeze > $S/logs/alphatims.pip-freeze 2>&1
FBPY=$(dirname $FB)/python
$FBPY -c 'import fastag_bench.convert as c; print(c.__file__)' > $S/logs/mgf-filter.module 2>&1
sha256sum $(cat $S/logs/mgf-filter.module) > $S/logs/mgf-filter.sha256
echo "stage start $(date -Is)" >> $S/STATUS
blocks() { grep -c '^BEGIN IONS' "$1" || true; }
ends()   { grep -c '^END IONS' "$1" || true; }
tail -n +2 "$RUNS" | while IFS=$'\t' read -r id class tier acc dep route src mz tol inst note; do
  out=$S/in/$id.mgf
  # a done marker holds route, source path and sha256, and the outputs' sha256; it counts only if all still match
  if [ -e $S/done/$id ] && [ "$(cat $S/done/$id)" = "$(echo "$route $src $(sha256sum < "$src" | cut -d' ' -f1)"; \
       cd $S/in && sha256sum $id.mgf $( [ "$mz" != "-" ] && echo $id.mzML ) 2>/dev/null)" ]; then
    echo "$id already done (marker verified)" >> $S/STATUS; continue
  fi
  rm -f $S/done/$id
  rm -f $out $out.part $S/in/$id.mzML $S/in/$id.mzML.part
  sha256sum "$src" > $S/logs/$id.source.sha256
  case $route in
    fc-mgf)
      LD_LIBRARY_PATH=$FCD/lib nice -n 10 $FCD/bin/FileConverter -in "$src" -out $out.part.mgf -out_type mgf \
        -no_progress -threads 8 > $S/logs/$id.fileconverter.log 2>&1
      mv $out.part.mgf $out.part
      if [ "$mz" != "-" ]; then cp "$src" $S/in/$id.mzML.part; cmp "$src" $S/in/$id.mzML.part; fi ;;
    alphatims-mgf)
      d=$S/tmp/$id; rm -rf $d; mkdir -p $d/raw $d/export
      case $src in
        *.zip) unzip -q "$src" -x '__MACOSX/*' -d $d/raw ;;
        *.7z)  7z x -o$d/raw "$src" > $S/logs/$id.7z.log ;;
      esac
      mapfile -t dd < <(find $d/raw -maxdepth 2 -type d -name '*.d')
      [ ${#dd[@]} = 1 ] && [ -s "${dd[0]}/analysis.tdf" ] || { echo "$id: expected one .d with analysis.tdf" >&2; exit 4; }
      nice -n 10 "$AT" export mgf "${dd[0]}" --output_folder $d/export --centroiding_window 5 \
          --keep_n_most_abundant_peaks -1 --threads 32 --log_file $S/logs/$id.alphatims.log --disable_log_stream
      mapfile -t mg < <(find $d/export -maxdepth 1 -name '*.mgf')
      [ ${#mg[@]} = 1 ] || { echo "$id: expected one exported MGF" >&2; exit 4; }
      echo "exported_blocks $(blocks "${mg[0]}")" > $S/logs/$id.export.count
      "$FB" mgf-filter "${mg[0]}" $out.part > $S/logs/$id.mgf-filter.log 2>&1
      rm -rf $d ;;
    deposited-mgf)
      cp "$src" $out.part; cmp "$src" $out.part ;;
    *) echo "unknown route $route" >&2; exit 2 ;;
  esac
  nb=$(blocks $out.part); ne=$(ends $out.part)
  [ "$nb" -gt 0 ] && [ "$nb" = "$ne" ] || { echo "$id: MGF blocks $nb, ends $ne" >&2; exit 5; }
  mv $out.part $out
  [ -e $S/in/$id.mzML.part ] && mv $S/in/$id.mzML.part $S/in/$id.mzML
  ( echo "$route $src $(cut -d' ' -f1 $S/logs/$id.source.sha256)"; \
    cd $S/in && sha256sum $id.mgf $( [ "$mz" != "-" ] && echo $id.mzML ) ) > $S/done/$id
  echo "$id done $(date -Is) blocks $nb" >> $S/STATUS
done
# the planned set, nothing else
expected=$(tail -n +2 "$RUNS" | awk -F'\t' '{print $1".mgf"; if ($8!="-") print $1".mzML"}' | sort)
present=$(cd $S/in && ls -A | sort)
[ "$expected" = "$present" ] || { echo "staged set differs from runs.tsv" >&2; diff <(echo "$expected") <(echo "$present") >&2; exit 6; }
( cd $S/in && sha256sum * > $S/inputs.sha256 )
{
  echo -e "file\tbytes\tmgf_blocks"
  for f in $S/in/*; do
    n=-; case $f in *.mgf) n=$(blocks $f);; esac
    echo -e "$(basename $f)\t$(stat -c %s $f)\t$n"
  done
} > $S/inputs.tsv
cp "$RUNS" $S/runs.tsv
echo "copy to dax $(date -Is)" >> $S/STATUS
ssh dax "mkdir -p $B/in $B/stage-logs $B/opt/dtcache-21142 && cp /scratch/kohlbach/bench-1.21.3/dtcache/directag_intensity_ranksum_bins.cache $B/opt/dtcache-21142/"
rsync -a --delete $S/in/ dax:$B/in/
rsync -a $S/inputs.sha256 $S/inputs.tsv $S/runs.tsv dax:$B/
rsync -a $S/logs/ dax:$B/stage-logs/
ssh dax "cd $B/in && sha256sum -c ../inputs.sha256" > $S/logs/dax-copy.sha256.check
echo "stage DONE $(date -Is)" >> $S/STATUS
touch $S/DONE
