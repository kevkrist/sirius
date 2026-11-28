#!/bin/bash
# Builds every commit of origin/main..prod/xfer-main (sirius_unittest + sirius_cuda_fault_test, release) in wt-review-xfer; one lock hold per commit.
R=/opt/dlami/nvme/dfperf; W=$R/wt-review-xfer; out=$R/runs/xfer_rr/logs/percommit_xfer.txt
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $W || exit 2
for c in $(git rev-list --reverse origin/main..prod/xfer-main); do
  git checkout -q --detach $c || exit 3
  flock $R/machine.lock pixi run cmake --build build/release --target sirius_unittest sirius_cuda_fault_test > $R/runs/xfer_rr/logs/pc_$(git rev-parse --short $c).log 2>&1; rc=$?
  echo "$(git rev-parse --short $c) rc=$rc $(date +%T) | $(git log -1 --format=%s $c)" >> $out
done
# the unite commit carries its own tests: run them at that commit
c=$(git log --format=%h --grep='add unite' origin/main..prod/xfer-main); git checkout -q --detach $c
flock $R/machine.lock pixi run cmake --build build/release --target sirius_unittest sirius_cuda_fault_test > /dev/null 2>&1
flock $R/machine.lock pixi run build/release/test/cpp/sirius_unittest "[unite],[union_plan],[host_or],[peer_islands]" 2>&1 | tail -2 | tr '\n' ' ' >> $out; echo " <- sirius_unittest at $c" >> $out
flock $R/machine.lock pixi run build/release/test/cpp/sirius_cuda_fault_test "[unite]" 2>&1 | tail -2 | tr '\n' ' ' >> $out; echo " <- sirius_cuda_fault_test at $c" >> $out
