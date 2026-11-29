#!/bin/bash
# walk.sh <branch> [first index]: build (3 targets) and test every commit of 3de4ff90..<branch> in wt-s6-split.
# One lock hold per build and per test run. Results: $R/runs/s6v/walk.status, logs $R/runs/s6v/logs/walk_<n>_*.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit PATH=$R/pixi-new:$PATH
W=$R/wt-s6-split; branch=$1; first=${2:-1}
specs=( "" "[dynamic_filter][channel_lifecycle]" "[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle]"
 "[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[closure_wake]" )
full="[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[closure_wake],[early_probe],[physical_concat]"
n=0
for c in $(git -C $R/repo rev-list --reverse 3de4ff90..$branch); do
  n=$((n+1)); [ $n -lt $first ] && continue
  spec=${specs[$n]:-$full}
  cd $W && git checkout -q --detach $c || { echo "$n $c checkout failed" >> $R/runs/s6v/walk.status; exit 1; }
  flock $R/machine.lock timeout 3300 pixi run make BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $R/runs/s6v/logs/walk_${n}_build.log 2>&1; brc=$?
  trc=skipped; res=
  if [ $brc = 0 ]; then
    flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$spec" > $R/runs/s6v/logs/walk_${n}_test.log 2>&1; trc=$?
    res=$(grep -E "All tests passed|test cases:" $R/runs/s6v/logs/walk_${n}_test.log | tail -1)
  fi
  echo "$n $(git rev-parse --short $c) build=$brc test=$trc [$res] $(date +%T) | $(git log -1 --format=%s $c)" >> $R/runs/s6v/walk.status
done
echo "walk done $(date +%T)" >> $R/runs/s6v/walk.status
