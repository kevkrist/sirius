#!/bin/bash
# Usage: pc.sh <worktree> [pre-commit args...]   (default: files changed against origin/main)
R=/opt/dlami/nvme/dfperf; w=$1; shift
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
cd $R/$w || exit 2
if [ $# -eq 0 ]; then set -- run --from-ref origin/main --to-ref HEAD; fi
pixi run pre-commit "$@"
