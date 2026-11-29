#!/bin/bash
# group.sh <label> <arm> <iters> <q1,q2,...> : one process per query, each under the machine lock.
# env CFG (TEST configs), SIRIUS_LOG_LEVEL pass through.
R=/opt/dlami/nvme/dfperf
label=$1; arm=$2; iters=$3; qs=$4
for q in ${qs//,/ }; do
  flock $R/machine.lock $R/runs/s6r2/bin/one_query.sh $label $arm $q $iters
  echo "- $(date +%T) ${CFG:+CFG=$(basename $CFG) }one_query $label $arm q$q iters=$iters rc=$?" >> $R/runs/s6r2/status.txt
done
echo "- $(date +%T) group $label $arm [$qs] done" >> $R/runs/s6r2/status.txt
