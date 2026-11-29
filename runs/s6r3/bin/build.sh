#!/bin/bash
# build.sh <worktree> <logname> [make args...]: build under the machine lock.
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
W=$1; name=$2; shift 2
cd $W && flock $R/machine.lock timeout 3300 pixi run make "$@" > $R/runs/s6r3/logs/$name.log 2>&1
rc=$?
echo "build $W $name rc=$rc $(date +%T) head=$(git rev-parse --short HEAD)" >> $R/runs/s6r3/status.txt
exit $rc
