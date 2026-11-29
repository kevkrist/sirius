#!/bin/bash
# maketest.sh <worktree dir>: full `pixi run make test` under the machine lock; log runs/s6r3/logs/maketest.log
. /opt/dlami/nvme/dfperf/runs/s6m/bin/env.sh
cd $1 || exit 2
flock $R/machine.lock pixi run make test > $R/runs/s6r3/logs/maketest.log 2>&1; rc=$?
echo "make test $1 $(git rev-parse --short=8 HEAD) rc=$rc $(date +%T)" >> $R/runs/s6r3/status.txt
exit $rc
