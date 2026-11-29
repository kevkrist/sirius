#!/bin/bash
# build targets in a worktree under the machine lock. Usage: bt.sh <worktree> <log> [targets...]
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
W=$1; LOG=$2; shift 2
T="${*:-sirius_library sirius_unittest sirius_cuda_fault_test}"
cd $W && flock $R/machine.lock timeout 3300 pixi run make BUILD_TARGETS="$T" > $LOG 2>&1
rc=$?
echo "bt rc=$rc $(date +%T) wt=$W head=$(git rev-parse --short HEAD) targets=$T" >> $R/runs/s6/build.status
grep -E "error:|Error " $LOG | head -30
exit $rc
