#!/bin/bash
# Usage: tb.sh <worktree> <log name> <targets...>   build cmake targets (release) under the machine lock
R=/opt/dlami/nvme/dfperf; w=$1; name=$2; shift 2
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock pixi run cmake --build build/release --target "$@" > $R/runs/xfer_r2/logs/$name.log 2>&1; rc=$?
echo "build $w $(git rev-parse --short HEAD) [$*] rc=$rc $(date +%T)" | tee -a $R/runs/xfer_r2/logs/builds.txt
[ $rc -ne 0 ] && grep -n "error\b\|Error " $R/runs/xfer_r2/logs/$name.log | cut -c1-400 | head -${ERRS:-12}
exit $rc
