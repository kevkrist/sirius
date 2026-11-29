#!/bin/bash
# Usage: mt.sh <worktree> <name>   full `pixi run make test` under the machine lock; log runs/s6r4/logs/maketest_<name>.log, result line in maketest.txt
R=/opt/dlami/nvme/dfperf; w=$1; name=$2
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock pixi run make test > $R/runs/s6r4/logs/maketest_$name.log 2>&1; rc=$?
echo "make test $name $w $(git rev-parse --short=8 HEAD) rc=$rc $(date +%T) | $(grep -a 'exit [0-9]' $R/runs/s6r4/logs/maketest_$name.log | awk '{printf "%s=%s ", $1, $3}')" >> $R/runs/s6r4/logs/maketest.txt
