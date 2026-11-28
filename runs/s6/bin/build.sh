#!/bin/bash
# build wt-s6 (takes the machine lock itself). Usage: build.sh [make target...]; log $R/logs/build_s6.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/wt-s6 && flock $R/machine.lock pixi run make "$@" > $R/logs/build_s6.log 2>&1
rc=$?
echo "build rc=$rc $(date +%T) head=$(git rev-parse --short HEAD)" >> $R/runs/s6/build.status
grep -E "error|Error" $R/logs/build_s6.log | grep -v "Werror\|-error\|error_\|_error\|errors\.\|0 error" | head -30
exit $rc
