#!/bin/bash
# Usage: mid_test.sh <worktree> <n>...  : builds the n-th commit of X'..prod/stack2-2570-on-xfer and runs its [union_transfer] cases.
R=/opt/dlami/nvme/dfperf; w=$1; shift
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
for n in "$@"; do
  c=$(git rev-list --reverse prod/xfer-main..prod/stack2-2570-on-xfer | sed -n ${n}p)
  git checkout -q --detach $c || exit 3
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest" > $R/logs/s2mid_$n.log 2>&1 || { echo "$n build failed"; exit 1; }
  $R/runs/xfer_rr/bin/wt_test.sh s2_mid_${n}_union $w sirius_unittest "[union_transfer]" | cut -c1-40,100-260
done
