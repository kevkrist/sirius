#!/bin/bash
# walk.sh <branch> <first index> <last index>: build (3 targets) and test commits first..last of 6a613171..<branch> in
# wt-s6-split. One lock hold per build and per test run. Results: runs/s6r3/walk.status, logs runs/s6r3/logs/walk_<n>_*.log
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
W=$R/wt-s6-split; branch=$1; first=$2; last=$3; BASE=6a613171be5f24a3f3c78ae0ead59a63fb6a44a6
c12="[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle]"
specs=( "" "[dynamic_filter][channel_lifecycle]" "$c12" "$c12,[closure_wake]" "$c12,[closure_wake],[physical_partition]" )
full="$c12,[closure_wake],[physical_partition],[early_probe],[physical_concat]"
n=0
for c in $(git -C $R/repo rev-list --reverse $BASE..$branch); do
  n=$((n+1)); [ $n -lt $first ] && continue; [ $n -gt $last ] && break
  spec=${specs[$n]:-$full}
  cd $W && git checkout -q --detach $c || { echo "$n $c checkout failed" >> $R/runs/s6r3/walk.status; exit 1; }
  flock $R/machine.lock timeout 3000 pixi run make BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $R/runs/s6r3/logs/walk_${n}_build.log 2>&1; brc=$?
  trc=skipped; res=
  if [ $brc = 0 ]; then
    flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$spec" > $R/runs/s6r3/logs/walk_${n}_test.log 2>&1; trc=$?
    res=$(grep -E "All tests passed|test cases:" $R/runs/s6r3/logs/walk_${n}_test.log | tail -1)
  fi
  echo "$n $(git rev-parse --short $c) build=$brc test=$trc [$res] $(date +%T) | $(git log -1 --format=%s $c)" >> $R/runs/s6r3/walk.status
done
echo "walk $first-$last done $(date +%T)" >> $R/runs/s6r3/walk.status
