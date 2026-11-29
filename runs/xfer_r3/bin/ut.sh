#!/bin/bash
# Usage: ut.sh <worktree> <log name> <binary: sirius_unittest|sirius_cuda_fault_test> '<catch spec>' [env assignments...]   one test run under the machine lock
R=/opt/dlami/nvme/dfperf; w=$1; name=$2; bin=$3; spec=$4; shift 4
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
flock $R/machine.lock env "$@" timeout 2400 pixi run build/release/test/cpp/$bin "$spec" > $R/runs/xfer_r3/logs/$name.log 2>&1; rc=$?
echo "test $w $(git rev-parse --short=8 HEAD) $bin '$spec' $* rc=$rc $(date +%T) | $(grep -a 'test cases\|All tests passed' $R/runs/xfer_r3/logs/$name.log | tail -1)" | tee -a $R/runs/xfer_r3/logs/tests.txt
exit $rc
