#!/bin/bash
# Usage: wt_build.sh <worktree> [make target]   (one lock hold per build; log $R/logs/build_<worktree>.log)
R=/opt/dlami/nvme/dfperf; w=$1; shift
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock pixi run make "$@" > $R/runs/review_xfer/logs/build_$w.log 2>&1; rc=$?
echo "build $w $(git rev-parse --short HEAD) rc=$rc $(date +%T)" | tee -a $R/runs/review_xfer/logs/builds.txt
exit $rc
