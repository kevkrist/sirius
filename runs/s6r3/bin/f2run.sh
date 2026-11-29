#!/bin/bash
R=/opt/dlami/nvme/dfperf
$R/runs/s6r2/bin/build.sh r3_f2dbg_build || exit 1
CFG=$R/runs/s6r2/pressure/test_config_15g.yaml flock $R/machine.lock $R/runs/s6r2/bin/one_query.sh r3f2_15g rall 9 2
flock $R/machine.lock $R/runs/s6r2/bin/one_query.sh r3f2_bench rall 9 2
echo "f2run done $(date +%T)" >> $R/runs/s6r3/status.txt
