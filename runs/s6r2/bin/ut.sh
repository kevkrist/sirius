#!/bin/bash
# ut.sh <logname> '<catch2 spec>' [extra args]: run release unit tests of wt-review-s6-r2 under the lock.
. /opt/dlami/nvme/dfperf/runs/s6r2/bin/env.sh
W=$R/wt-review-s6-r2; name=$1; shift
cd $W && flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$@" > $R/runs/s6r2/logs/$name.log 2>&1
rc=$?
echo "ut $name rc=$rc $(date +%T) [$(grep -E 'All tests passed|test cases:|assertions:' $R/runs/s6r2/logs/$name.log | tail -2 | tr '\n' ' ')]" >> $R/runs/s6r2/status.txt
tail -${UT_TAIL:-12} $R/runs/s6r2/logs/$name.log
exit $rc
