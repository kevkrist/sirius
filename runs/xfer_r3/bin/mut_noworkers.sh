#!/bin/bash
# Mutation check (T1 hole 1): the builder hands no helper threads to unite. Expect the new builder-level test to FAIL. Restores the file afterwards.
R=/opt/dlami/nvme/dfperf; B=$R/runs/xfer_r3/bin; cd $R/wt-xfer || exit 2
f=src/cuda/sirius_dynamic_bloom_filter.cu; cp $f $R/tmp/mut_backup.cu
sed -i 's|                   _impl->host_or_workers);|                   nullptr);|' $f
$B/tb.sh wt-xfer mut_b sirius_unittest | tail -1
$B/ut.sh wt-xfer mut_noworkers sirius_unittest '[union_transfer],[multi_partition],[in_task_publication],[unite],[host_or]'
cp $R/tmp/mut_backup.cu $f
$B/tb.sh wt-xfer mut_restore sirius_library sirius_unittest sirius_cuda_fault_test | tail -1
echo "mutation done: $(grep -a 'FAILED\|shares its host ORs' $R/runs/xfer_r3/logs/mut_noworkers.log | head -4 | tr '\n' ' ')" >> $R/runs/xfer_r3/logs/tests.txt
