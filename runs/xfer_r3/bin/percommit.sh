#!/bin/bash
# Usage: percommit.sh <range-tip> [first n]  builds each commit of origin/main..<tip> in wt-review-xfer (3 targets) and runs its own tests; one lock hold per step.
R=/opt/dlami/nvme/dfperf; W=$R/wt-review-xfer; L=$R/runs/xfer_r3/logs; out=$L/percommit.txt; tip=$1; first=${2:-1}
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $W || exit 2
declare -A UNIT=( [1]="[peer_islands]" [2]="[peer_islands],[host_or],[pool_peer_access]" [3]="[union_plan]" [4]="[unite],[union_plan],[host_or],[peer_islands]" [5]="[unite],[union_transfer],[host_or],[accumulation_workspace],[multi_partition],[in_task_publication]" [6]="" )
declare -A FAULT=( [4]="[unite]" [5]="[cuda_status_fault]~[.]" )
n=0
for c in $(git rev-list --reverse origin/main..$tip); do
  n=$((n+1)); [ $n -lt $first ] && continue
  git checkout -q --detach $c || exit 3
  flock $R/machine.lock pixi run cmake --build build/release --target sirius_library sirius_unittest sirius_cuda_fault_test > $L/pc_$n.log 2>&1; rc=$?
  line="$n $(git rev-parse --short=8 $c) build rc=$rc"
  if [ $rc -eq 0 ] && [ -n "${UNIT[$n]}" ]; then
    r=$(flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_unittest "${UNIT[$n]}" 2>&1 | tail -2 | tr '\n' ' '); line="$line | unit ${UNIT[$n]}: $r"
  fi
  if [ $rc -eq 0 ] && [ -n "${FAULT[$n]}" ]; then
    r=$(flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_cuda_fault_test "${FAULT[$n]}" 2>&1 | tail -2 | tr '\n' ' '); line="$line | fault ${FAULT[$n]}: $r"
  fi
  echo "$line | $(git log -1 --format=%s $c) $(date +%T)" >> $out
  [ $rc -ne 0 ] && { grep -n "error" $L/pc_$n.log | cut -c1-300 | head -8 >> $out; exit 1; }
done
echo "percommit done $(date +%T)" >> $out
