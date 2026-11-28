#!/bin/bash
# Usage: wt_test.sh <log name> <worktree> <binary> <catch2 args...>  (lock held for the run)
R=/opt/dlami/nvme/dfperf; V=$R/runs/review_xfer; name=$1; w=$2; bin=$3; shift 3
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock timeout ${T:-1500} pixi run build/release/test/cpp/$bin "$@" > $V/logs/$name.log 2>&1; rc=$?
echo "test $name $w $bin $* rc=$rc: $(tail -3 $V/logs/$name.log | tr '\n' ' ')" | tee -a $V/logs/tests.txt
exit $rc
