#!/bin/bash
# sanitizer build of wt-review-s6-tsan. Usage: sbuild.sh <clang-tsan|clang-asan>; log $R/runs/s6r/logs/build_<preset>.log
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit
export PATH=$R/pixi-new:$PATH
P=$1
# Review-only workaround: conda clang does not demote `-isystem $CONDA_PREFIX/include` the way conda gcc does,
# so <re2/re2.h> and thrift resolve to the env copies instead of duckdb/third_party. Put those dirs first.
W=$R/wt-review-s6-tsan
SAN=${P#clang-}; [ $SAN = asan ] && SAN=address || SAN=thread
FL="-fsanitize=$SAN -fno-omit-frame-pointer -g -isystem $W/duckdb/third_party/re2 -isystem $W/duckdb/third_party/thrift"
cd $W && flock $R/machine.lock timeout 3300 pixi run make $P BUILD_TARGETS=sirius_unittest SIRIUS_CMAKE_FLAGS="-DCMAKE_C_COMPILER_LAUNCHER=sccache -DCMAKE_CXX_COMPILER_LAUNCHER=sccache -DCMAKE_CUDA_COMPILER_LAUNCHER=sccache -DCMAKE_LINKER_TYPE=MOLD '-DCMAKE_CXX_FLAGS=$FL'" >> $R/runs/s6r/logs/build_$P.log 2>&1
rc=$?
echo "- agentA build $P rc=$rc $(date +%T) head=$(git rev-parse --short HEAD) log=$R/runs/s6r/logs/build_$P.log" >> $R/notes/REVIEW_S6_PR_agentA.md
exit $rc
