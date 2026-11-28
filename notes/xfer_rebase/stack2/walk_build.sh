#!/bin/bash
# Usage: s2_walk.sh <worktree> <first n> [budget seconds]
# Builds the commits X'..prod/stack2-2570-on-xfer in order from the <first n>-th, one lock hold per commit, until one
# fails or the time budget is used. Result lines: $R/logs/s2walk.txt ; build logs: $R/logs/s2walk_<n>.log
R=/opt/dlami/nvme/dfperf; w=$1; first=$2; budget=${3:-2700}; start=$SECONDS
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
n=0
for c in $(git rev-list --reverse prod/xfer-main..prod/stack2-2570-on-xfer); do
  n=$((n+1)); [ $n -lt $first ] && continue
  [ $((SECONDS-start)) -gt $budget ] && { echo "budget used before $n"; exit 0; }
  git checkout -q --detach $c || exit 3
  t=$SECONDS
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $R/logs/s2walk_$n.log 2>&1; rc=$?
  echo "$n $(git rev-parse --short=8 HEAD) rc=$rc $((SECONDS-t))s | $(git log -1 --format=%s)" | tee -a $R/logs/s2walk.txt
  [ $rc -ne 0 ] && exit 1
done
echo "walk complete"
