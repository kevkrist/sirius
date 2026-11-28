#!/bin/bash
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/wt-review-s6 && flock $R/machine.lock timeout 3300 pixi run make "$@" > $R/runs/s6r/logs/build_review.log 2>&1
echo "build rc=$? $(date +%T)" >> $R/runs/s6r/logs/build.status
