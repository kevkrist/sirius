#!/bin/bash
# Usage: pc.sh <first> <last>: build commits first..last of origin/main..e7c52e04 (release, 3 targets) in wt-review-xfer-r2 and run each commit's own tests. One lock hold per step.
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
cd $W || exit 2
declare -A UNIT=( [1]="[peer_islands]" [2]="[peer_islands],[host_or],[pool_peer_access]" [3]="[union_plan]" [4]="[unite],[union_plan],[host_or],[peer_islands]" [5]="[unite],[union_transfer],[host_or],[accumulation_workspace],[multi_partition],[in_task_publication]" [6]="" )
declare -A FAULT=( [4]="[unite]" [5]="[cuda_status_fault]~[.]" )
n=0
for c in $(git rev-list --reverse origin/main..e7c52e04); do
  n=$((n+1)); [ $n -lt $1 ] && continue; [ $n -gt $2 ] && break
  git checkout -q --detach $c || exit 3
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $L/pc_$n.log 2>&1; rc=$?
  line="- percommit $n $(git rev-parse --short=8 $c) build rc=$rc"
  if [ $rc -eq 0 ] && [ -n "${UNIT[$n]}" ]; then
    r=$(flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_unittest "${UNIT[$n]}" 2>&1 | tail -2 | tr '\n' ' '); line="$line | unit ${UNIT[$n]}: $r"
  fi
  if [ $rc -eq 0 ] && [ -n "${FAULT[$n]}" ]; then
    r=$(flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_cuda_fault_test "${FAULT[$n]}" 2>&1 | tail -2 | tr '\n' ' '); line="$line | fault ${FAULT[$n]}: $r"
  fi
  echo "$line | $(git log -1 --format=%s $c) $(date +%T)" >> $N
  [ $rc -ne 0 ] && { grep -n "error" $L/pc_$n.log | cut -c1-300 | head -8 >> $N; exit 1; }
done
