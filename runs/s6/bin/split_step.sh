#!/bin/bash
# Usage: split_step.sh '<catch spec>'   builds wt-s6-split at its current HEAD (make release: library + unit tests) and runs
# the given unit-test spec, one lock hold each. Appends to $R/runs/s6/split.status.
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit PATH=$R/pixi-new:$PATH
cd $R/wt-s6-split || exit 2
h=$(git rev-parse --short HEAD); subj=$(git log -1 --format=%s)
flock $R/machine.lock pixi run make release > $R/logs/build_s6_split_$h.log 2>&1; rc=$?
echo "$(date +%T) $h build rc=$rc :: $subj" >> $R/runs/s6/split.status
[ $rc = 0 ] || exit $rc
flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_unittest "$1" > $R/logs/test_s6_split_$h.log 2>&1; rc=$?
echo "$(date +%T) $h tests '$1' rc=$rc :: $(grep -E 'All tests passed|test cases:' $R/logs/test_s6_split_$h.log | tail -1)" >> $R/runs/s6/split.status
exit $rc
