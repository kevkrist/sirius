#!/bin/bash
# Usage: srun.sh <tsan|asan|lsan|rel> <logname> <binary> '<catch2 spec>' [extra catch args]; log $L/<logname>.log ; env REVIEW_MUT passes through
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
kind=$1; name=$2; bin=$3; shift 3
case $kind in
  tsan) dir=clang-tsan; export TSAN_OPTIONS="suppressions=$W/tsan.supp:ignore_noninstrumented_modules=1:halt_on_error=0:history_size=7:detect_deadlocks=0";;
  asan) dir=clang-asan; export ASAN_OPTIONS="protect_shadow_gap=0:detect_leaks=0:halt_on_error=0:abort_on_error=1";;
  lsan) dir=clang-asan; export SIRIUS_REVIEW_LSAN=1 ASAN_OPTIONS="protect_shadow_gap=0:detect_leaks=1:halt_on_error=0:abort_on_error=0" LSAN_OPTIONS="print_suppressions=1:max_leaks=40${LSAN_SUPP:+:suppressions=$LSAN_SUPP}";;
  rel) dir=release;;
esac
[ $kind != rel ] && export LD_LIBRARY_PATH=$W/.pixi/envs/default/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
log=$L/$name.log
cd $W && flock $R/machine.lock timeout ${UT_TIMEOUT:-2400} pixi run build/$dir/test/cpp/$bin "$@" > $log 2>&1
rc=$?
echo "- run $kind${REVIEW_MUT:+ MUT=$REVIEW_MUT} $bin '$1' rc=$rc $(date +%T) log=$log sanitizer-reports=$(grep -c 'WARNING: ThreadSanitizer\|ERROR: AddressSanitizer\|ERROR: LeakSanitizer' $log) | $(tail -2 $log | tr '\n' ' ' | cut -c1-200)" >> $N
exit $rc
