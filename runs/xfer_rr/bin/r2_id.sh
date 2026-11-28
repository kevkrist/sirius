#!/bin/bash
R=/opt/dlami/nvme/dfperf; B=$R/runs/xfer_rr/bin
$B/abba_q.sh r2 main=wt-main xfer=wt-xfer baab 6 21 7 10 6
