#!/bin/bash
# run sanitizer unit tests of wt-review-s6-tsan under the machine lock.
# Usage: srun.sh <tsan|asan|lsan> <logname> '<catch2 spec>' [extra catch args]; log $R/runs/s6r/logs/<logname>.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit
export PATH=$R/pixi-new:$PATH
kind=$1; name=$2; shift 2
W=$R/wt-review-s6-tsan
case $kind in
  tsan) dir=clang-tsan; export TSAN_OPTIONS="suppressions=$W/tsan.supp:ignore_noninstrumented_modules=1:halt_on_error=0:history_size=7:detect_deadlocks=0";;
  asan) dir=clang-asan; export ASAN_OPTIONS="protect_shadow_gap=0:detect_leaks=0:halt_on_error=0:abort_on_error=1";;
  lsan) dir=clang-asan; export SIRIUS_REVIEW_LSAN=1 ASAN_OPTIONS="protect_shadow_gap=0:detect_leaks=1:halt_on_error=0:abort_on_error=0" LSAN_OPTIONS="print_suppressions=1:max_leaks=40${LSAN_SUPP:+:suppressions=$LSAN_SUPP}";;
esac
export LD_LIBRARY_PATH=$W/.pixi/envs/default/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
log=$R/runs/s6r/logs/$name.log
cd $W && flock $R/machine.lock timeout ${UT_TIMEOUT:-2400} pixi run build/$dir/test/cpp/sirius_unittest "$@" > $log 2>&1
rc=$?
echo "- agentA run $kind '$1' rc=$rc $(date +%T) log=$log reports=$(grep -c 'WARNING: ThreadSanitizer\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' $log)" >> $R/notes/REVIEW_S6_PR_agentA.md
tail -${UT_TAIL:-15} $log
exit $rc
