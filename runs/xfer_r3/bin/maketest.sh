#!/bin/bash
# Usage: maketest.sh <worktree>   full `pixi run make test` under the machine lock; result line in runs/xfer_r3/logs/maketest.txt
R=/opt/dlami/nvme/dfperf; w=$1
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock pixi run make test > $R/runs/xfer_r3/logs/maketest_$w.log 2>&1; rc=$?
echo "make test $w $(git rev-parse --short=8 HEAD) rc=$rc $(date +%T) | $(grep -a -i 'passed\|failed' $R/runs/xfer_r3/logs/maketest_$w.log | tail -3 | tr '\n' ' ' | cut -c1-300)" >> $R/runs/xfer_r3/logs/maketest.txt
