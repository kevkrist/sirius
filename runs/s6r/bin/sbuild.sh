#!/bin/bash
# sanitizer build of wt-review-s6-tsan. Usage: sbuild.sh <clang-tsan|clang-asan>; log $R/runs/s6r/logs/build_<preset>.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit
export PATH=$R/pixi-new:$PATH
P=$1
cd $R/wt-review-s6-tsan && flock $R/machine.lock timeout 3300 pixi run make $P BUILD_TARGETS=sirius_unittest >> $R/runs/s6r/logs/build_$P.log 2>&1
rc=$?
echo "- agentA build $P rc=$rc $(date +%T) head=$(git rev-parse --short HEAD) log=$R/runs/s6r/logs/build_$P.log" >> $R/notes/REVIEW_S6_PR_agentA.md
exit $rc
