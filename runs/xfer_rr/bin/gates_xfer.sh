#!/bin/bash
R=/opt/dlami/nvme/dfperf; B=$R/runs/xfer_rr/bin
$B/wt_test.sh gate_unit wt-xfer sirius_unittest "[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]" | cut -c1-80
$B/wt_test.sh gate_fault wt-xfer sirius_cuda_fault_test "[cuda_status_fault]~[.]" | cut -c1-80
$B/pc.sh wt-xfer > $R/runs/xfer_rr/logs/precommit_xfer.log 2>&1; echo "pre-commit rc=$?" >> $R/runs/xfer_rr/logs/tests.txt
