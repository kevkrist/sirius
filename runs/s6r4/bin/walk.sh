#!/bin/bash
# walk.sh [budget seconds]: builds (3 targets, release) the 10 commits prod/stack4-2570-on-xfer..prod/s6 in order in
# $R/wt-s6-split, one lock hold per build. Every commit's diff is identical to its round-3 counterpart's (patch-id), so
# commits are built only; the round-3 full spec runs once, at the head. Resumable: a commit whose tree already has
# "build=0" in runs/s6r4/logs/walk.txt is skipped. Logs: runs/s6r4/logs/walk_<n>_build.log, walk_10_test.log
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
W=$R/wt-s6-split; L=$R/runs/s6r4/logs; budget=${1:-2700}; start=$SECONDS
full="[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[closure_wake],[physical_partition],[early_probe],[physical_concat]"
n=0
for c in $(git -C $R/repo rev-list --reverse prod/stack4-2570-on-xfer..prod/s6); do
  n=$((n+1)); tree=$(git -C $R/repo rev-parse --short=8 $c^{tree})
  want="build=0"; [ $n = 10 ] && want="build=0 test=0"
  grep -q "^$n .* tree=$tree $want" $L/walk.txt 2>/dev/null && continue
  [ $((SECONDS-start)) -gt $budget ] && { echo "budget used before $n"; exit 0; }
  cd $W && git checkout -q --detach $c || { echo "$n $c checkout failed"; exit 1; }
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $L/walk_${n}_build.log 2>&1; brc=$?
  trc=none; res=
  if [ $brc = 0 ] && [ $n = 10 ]; then
    flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$full" > $L/walk_${n}_test.log 2>&1; trc=$?
    res=$(grep -E "All tests passed|test cases:" $L/walk_${n}_test.log | tail -1)
  fi
  echo "$n $(git rev-parse --short=8 $c) tree=$tree build=$brc test=$trc [$res] $(date +%T) | $(git log -1 --format=%s $c)" | tee -a $L/walk.txt
  [ $brc = 0 ] || exit 1
done
echo "walk complete"
