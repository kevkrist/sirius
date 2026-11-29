#!/bin/bash
# Usage: walk_build.sh [budget seconds] [last n]
# Builds the commits prod/xfer-main..prod/stack4-2570-on-xfer in order in $R/wt-stack3, one lock hold per build and per
# test run, until one fails or the time budget is used. Resumable: a commit whose tree already has a line "rc=0" (and,
# when it has own tests, "test=0") in $R/logs/s4walk.txt is skipped. Own tests run at the commits whose diff differs
# from the stack3 counterpart's (TESTS below); the others are built only.
# Result lines: $R/logs/s4walk.txt ; logs: $R/logs/s4walk_<n>.log, s4walk_<n>_test.log
R=/opt/dlami/nvme/dfperf; w=wt-stack3; budget=${1:-2700}; last=${2:-25}; start=$SECONDS
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
U="[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[construction_plan],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"
declare -A TESTS=( [1]="$U" [8]="[construction]" [9]="[construction]" [15]="$U" [17]="$U" [18]="[config_create]" [21]="[construction]" [23]="[construction],[construction_plan]" )
cd $R/$w || exit 2
n=0
for c in $(git rev-list --reverse prod/xfer-main..prod/stack4-2570-on-xfer); do
  n=$((n+1)); [ $n -gt $last ] && break
  tree=$(git rev-parse --short=8 $c^{tree}); spec=${TESTS[$n]}
  if grep -q "^$n .* tree=$tree rc=0 .*test=\(0\|none\)" $R/logs/s4walk.txt 2>/dev/null; then continue; fi
  [ $((SECONDS-start)) -gt $budget ] && { echo "budget used before $n"; exit 0; }
  git checkout -q --detach $c || exit 3
  t=$SECONDS
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $R/logs/s4walk_$n.log 2>&1; rc=$?
  took=$((SECONDS-t)); trc=none; res=
  if [ $rc -eq 0 ] && [ -n "$spec" ]; then
    flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$spec" > $R/logs/s4walk_${n}_test.log 2>&1; trc=$?
    res=$(grep -E "All tests passed|test cases:" $R/logs/s4walk_${n}_test.log | tail -1)
  fi
  echo "$n $(git rev-parse --short=8 HEAD) tree=$tree rc=$rc ${took}s test=$trc [$res] $(date +%T) | $(git log -1 --format=%s)" | tee -a $R/logs/s4walk.txt
  { [ $rc -ne 0 ] || { [ "$trc" != none ] && [ "$trc" != 0 ]; }; } && exit 1
done
echo "walk complete"
