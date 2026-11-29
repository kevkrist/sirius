#!/bin/bash
# Usage: mut.sh <mutation|none> ...   runs the unit + fault sets of the release build under REVIEW_MUT and summarizes which test files fail.
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
cd $W
UNIT="[unite],[union_plan],[union_transfer],[multi_partition],[in_task_publication],[accumulation_workspace],[publisher]"
for m in "$@"; do
  [ $m = none ] && unset REVIEW_MUT || export REVIEW_MUT=$m
  flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_unittest "$UNIT" > $L/mut_${m}_unit.log 2>&1; ru=$?
  flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_cuda_fault_test "[cuda_status_fault]~[.],[unite]" > $L/mut_${m}_fault.log 2>&1; rf=$?
  files=$(cat $L/mut_${m}_unit.log $L/mut_${m}_fault.log | grep -o "test/cpp/[a-z_/]*\.[ch]pp:[0-9]*: FAILED" | sed 's/:[0-9]*: FAILED//' | sort | uniq -c | awk '{printf "%s x%s; ", $2, $1}')
  echo "- MUT $m: unit rc=$ru ($(tail -1 $L/mut_${m}_unit.log | cut -c1-90)) fault rc=$rf ($(tail -1 $L/mut_${m}_fault.log | cut -c1-90)) failing files: ${files:-none}" >> $N
done
