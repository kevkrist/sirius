#!/bin/bash
# Usage: mut2.sh <visible devices, e.g. 0,1> <mutation|none> ...  as mut.sh but on a subset of the GPUs (another topology).
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
cd $W; vis=$1; shift; tag=v${vis//,/}
export CUDA_VISIBLE_DEVICES=$vis
UNIT="[unite],[union_plan],[union_transfer],[multi_partition],[in_task_publication],[accumulation_workspace],[publisher]"
for m in "$@"; do
  [ $m = none ] && unset REVIEW_MUT || export REVIEW_MUT=$m
  flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_unittest "$UNIT" > $L/mut_${tag}_${m}_unit.log 2>&1; ru=$?
  flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_cuda_fault_test "[cuda_status_fault]~[.],[unite]" > $L/mut_${tag}_${m}_fault.log 2>&1; rf=$?
  files=$(cat $L/mut_${tag}_${m}_unit.log $L/mut_${tag}_${m}_fault.log | grep -o "test/cpp/[a-z_/]*\.[ch]pp:[0-9]*: FAILED" | sed 's/:[0-9]*: FAILED//; s#test/cpp/[a-z]*/##' | sort | uniq -c | awk '{printf "%s x%s; ", $2, $1}')
  echo "- MUT2 GPUs=$vis $m: unit rc=$ru [$(grep -h 'test cases' $L/mut_${tag}_${m}_unit.log | tail -1 | cut -c1-70)] fault rc=$rf [$(grep -h 'test cases' $L/mut_${tag}_${m}_fault.log | tail -1 | cut -c1-70)] skipped=$(cat $L/mut_${tag}_${m}_unit.log $L/mut_${tag}_${m}_fault.log | grep -c 'skipping') failing: ${files:-none}" >> $N
done
