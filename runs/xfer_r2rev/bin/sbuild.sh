#!/bin/bash
# Usage: sbuild.sh <clang-tsan|clang-asan> [targets]   sanitizer build of wt-review-xfer-r2 (current checkout) under the machine lock.
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
P=$1; T=${2:-sirius_unittest}
SAN=${P#clang-}; [ $SAN = asan ] && SAN=address || SAN=thread
FL="-fsanitize=$SAN -fno-omit-frame-pointer -g"; export SIRIUS_REVIEW_INC=$R/runs/s6r/inc
cd $W && flock $R/machine.lock timeout 3300 pixi run make $P BUILD_TARGETS="$T" SIRIUS_CMAKE_FLAGS="-DCMAKE_C_COMPILER_LAUNCHER=sccache -DCMAKE_CXX_COMPILER_LAUNCHER=sccache -DCMAKE_CUDA_COMPILER_LAUNCHER=sccache -DCMAKE_LINKER_TYPE=MOLD '-DCMAKE_CXX_FLAGS=$FL'" >> $L/build_$P.log 2>&1
rc=$?
echo "- sanitizer build $P [$T] rc=$rc $(date +%T) head=$(git rev-parse --short HEAD) log=$L/build_$P.log" >> $N
exit $rc
