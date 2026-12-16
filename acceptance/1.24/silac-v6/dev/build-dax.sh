#!/bin/bash
# silac-next: build FASTag (feat/silac-v6 working tree, rsynced to src/) on dax against the efc03828 vendor install.
set -uo pipefail
W=/scratch/kohlbach/w1216-silac-next; cd $W
OPT=/ceph/ibmi/abi/oliver/opt
export MAMBA_ROOT_PREFIX=$HOME/micromamba; eval "$($HOME/.local/bin/micromamba shell hook -s bash)"
set +u; micromamba activate /ceph/ibmi/abi/oliver/envs/fastag-omsdev; set -u
OMS=$OPT/openms-develop-efc03828-vendor
export DOTNET_ROOT=$OPT/dotnet-8
B=${1:-build}; S=${2:-src}
rm -f $W/$B.DONE
echo "=== $(date '+%F %T') configure"
cmake -S $W/$S -B $W/$B -G Ninja -DCMAKE_BUILD_TYPE=Release -DOpenMS_DIR=$OMS/lib/cmake/OpenMS \
  -DCMAKE_PREFIX_PATH="$OMS;$CONDA_PREFIX" > $W/$B.configure.log 2>&1 || { echo BUILD_FAIL configure; tail -20 $W/$B.configure.log; touch $W/$B.DONE; exit 1; }
echo "=== $(date '+%F %T') build"
nice -n 5 cmake --build $W/$B --parallel 32 > $W/$B.log 2>&1; rc=$?
echo "=== $(date '+%F %T') build rc $rc"
[ $rc = 0 ] && $W/$B/FASTag --version 2>&1 | head -2
[ $rc = 0 ] && echo BUILD_OK || { grep -E "error|FAILED" $W/$B.log | head -30; echo BUILD_FAIL; }
touch $W/$B.DONE
