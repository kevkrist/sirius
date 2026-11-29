#!/bin/bash
# Usage: walk_build.sh <worktree> <first n> [budget seconds] [xfer ref] [2570 head ref]
# Builds the commits <xfer ref>..<2570 head ref> in order from the <first n>-th, one lock hold per commit, until one
# fails or the time budget is used; after each build, clang-format (pre-commit hook) on the files that differ from the
# same commit of the old stack. Result lines: $R/logs/s3walk.txt (n commit tree rc seconds fmt) ; logs: $R/logs/s3walk_<n>.log
R=/opt/dlami/nvme/dfperf; w=$1; first=$2; budget=${3:-2700}; xfer=${4:-prod/xfer-main}; head=${5:-prod/stack3-2570-on-xfer}; start=$SECONDS
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
old=($(git rev-list --reverse prod/xfer-main-round1..prod/stack2-2570-on-xfer))
n=0
for c in $(git rev-list --reverse $xfer..$head); do
  n=$((n+1)); [ $n -lt $first ] && continue
  [ $((SECONDS-start)) -gt $budget ] && { echo "budget used before $n"; exit 0; }
  git checkout -q --detach $c || exit 3
  t=$SECONDS
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > $R/logs/s3walk_$n.log 2>&1; rc=$?
  took=$((SECONDS-t))
  files=$(git diff --name-only ${old[$((n-1))]} $c | grep -E '\.(cpp|hpp|cu)$' | while read f; do [ -f "$f" ] && echo "$f"; done)
  if $R/runs/xfer_rr/bin/pc.sh $w run clang-format --files $files > $R/logs/s3walk_fmt_$n.log 2>&1 && git diff --quiet; then fmt=clean; else fmt=UNCLEAN; git checkout -q -- .; fi
  echo "$n $(git rev-parse --short=8 HEAD) tree=$(git rev-parse --short=8 HEAD^{tree}) rc=$rc ${took}s fmt=$fmt | $(git log -1 --format=%s)" | tee -a $R/logs/s3walk.txt
  [ $rc -ne 0 ] && exit 1
  # MID="15 17": run the [union_transfer] cases at those commits (where the union transfer test changes)
  for m in $MID; do [ "$m" = "$n" ] && $R/runs/xfer_rr/bin/wt_test.sh s3_mid_${n}_union $w sirius_unittest "[union_transfer]" | cut -c1-40,100-260; done
done
echo "walk complete"
