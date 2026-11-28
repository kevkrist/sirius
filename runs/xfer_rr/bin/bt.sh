#!/bin/bash
# build wt-xfer then the new/touched tests
R=/opt/dlami/nvme/dfperf; B=$R/runs/xfer_rr/bin
$R/tmp/wt_build.sh wt-xfer || { grep -n "error" $R/logs/build_wt-xfer.log | cut -c1-300 | head -8; exit 1; }
$B/wt_test.sh new_unit wt-xfer sirius_unittest "[unite],[host_or],[union_plan],[union_transfer]~[.]" | cut -c1-330
$B/wt_test.sh new_fault wt-xfer sirius_cuda_fault_test "[unite]" | cut -c1-330
