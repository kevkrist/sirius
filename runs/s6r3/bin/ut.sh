#!/bin/bash
# ut.sh <worktree> <logname> '<catch2 spec>': run release unit tests under the machine lock.
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
W=$1; name=$2; spec=$3
cd $W && flock $R/machine.lock timeout 3000 pixi run build/release/test/cpp/sirius_unittest "$spec" > $R/runs/s6r3/logs/$name.log 2>&1
rc=$?
echo "ut $W $name rc=$rc $(date +%T) head=$(git rev-parse --short HEAD) [$(grep -E 'All tests passed|test cases:|assertions:' $R/runs/s6r3/logs/$name.log | tail -2 | tr '\n' ' ')]" >> $R/runs/s6r3/status.txt
exit $rc
