#!/bin/bash
# F6 experiment: build wt-xfer (affinity reset removed), then q21 DEBUG pass (2 iterations), one lock hold each.
R=/opt/dlami/nvme/dfperf
$R/tmp/wt_build.sh wt-xfer || exit 1
flock $R/machine.lock env REPO=$R/wt-xfer SIRIUS_LOG_LEVEL=debug $R/runs/xfer_rr/bin/one_query.sh exp_noreset 21 3
