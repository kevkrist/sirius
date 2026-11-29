#!/bin/bash
# 2570 head (wt-stack3, built by the developer): DF unit tag set, fault set, shadow rule on q21 / q8 (DEBUG log, 2 iterations).
. /opt/dlami/nvme/dfperf/runs/xfer_r2rev/bin/env.sh
cd $R/wt-stack3 || exit 2
echo "- stack3-2570 wt-stack3 head=$(git rev-parse --short HEAD)" >> $N
TAGS="[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[construction_plan],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"
flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$TAGS" > $L/s3_2570_unit.log 2>&1; echo "- stack3-2570 unit rc=$? $(tail -2 $L/s3_2570_unit.log | tr '\n' ' ')" >> $N
flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_cuda_fault_test "[cuda_status_fault]~[.]" > $L/s3_2570_fault.log 2>&1; echo "- stack3-2570 fault rc=$? $(tail -2 $L/s3_2570_fault.log | tr '\n' ' ')" >> $N
for q in 21 8; do
  SIRIUS_LOG_LEVEL=debug REPO=$R/wt-stack3 flock $R/machine.lock $D/bin/one_query.sh shadow_s3 $q 2
  f=$(ls -t $D/shadow_s3/tpch_*_q$q/log_dir/sirius_*.log | head -1)
  echo "- stack3-2570 shadow q$q: decision=skip $(grep -c 'dynamic_filter_shadow.*decision=skip' $f), decision=build $(grep -c 'dynamic_filter_shadow.*decision=build' $f), reason=shadowed $(grep -c 'reason=shadowed' $f), Bloom-arrays lines: $(grep -o 'constructed filters published (Bloom arrays: [^)]*)' $f | sort | uniq -c | tr '\n' ';') log=$f" >> $N
  grep 'dynamic_filter_shadow.*decision=skip' $f | head -2 | cut -c1-330 >> $N
done
