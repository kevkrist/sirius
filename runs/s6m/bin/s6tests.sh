#!/bin/bash
# s6tests.sh <worktree> <logname> [catch2 spec]: run the S6 unit-test selection under the machine lock.
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
W=$1; name=$2
spec=${3:-"[early_probe],[physical_concat],[closure_wake],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[physical_partition]"}
cd $W && flock $R/machine.lock timeout 3000 pixi run build/release/test/cpp/sirius_unittest "$spec" > $R/runs/s6m/logs/$name.log 2>&1
rc=$?
echo "s6tests $W $name rc=$rc $(date +%T) head=$(git rev-parse --short HEAD) [$(grep -E 'All tests passed|test cases:|assertions:' $R/runs/s6m/logs/$name.log | tail -2 | tr '\n' ' ')]" >> $R/runs/s6m/status.txt
exit $rc
