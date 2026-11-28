#!/bin/bash
# run unit tests of wt-s6 under the machine lock. Usage: ut.sh '<catch2 spec>' [extra args]; log $R/runs/s6/logs/ut_<n>.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
export SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit
W=${W:-$R/wt-s6}
cd $W && flock $R/machine.lock timeout ${UT_TIMEOUT:-1500} pixi run build/release/test/cpp/sirius_unittest "$@" 2>&1 | tail -${UT_TAIL:-12}
