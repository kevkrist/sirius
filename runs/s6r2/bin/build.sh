#!/bin/bash
# build.sh <logname> [make args...]: build wt-review-s6-r2 under the machine lock.
. /opt/dlami/nvme/dfperf/runs/s6r2/bin/env.sh
W=$R/wt-review-s6-r2; name=$1; shift
cd $W && flock $R/machine.lock timeout 3300 pixi run make "$@" > $R/runs/s6r2/logs/$name.log 2>&1
rc=$?
echo "build $name rc=$rc $(date +%T) head=$(git rev-parse --short HEAD)" >> $R/runs/s6r2/status.txt
exit $rc
