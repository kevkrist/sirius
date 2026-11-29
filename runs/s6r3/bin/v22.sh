#!/bin/bash
# v22.sh <label> <q...>: instrumented head (wt-review-s6-r2), benchmark config, 2 iterations per query, one lock hold each.
R=/opt/dlami/nvme/dfperf; label=$1; shift
for q in "$@"; do
  flock $R/machine.lock timeout 900 $R/runs/s6r3/bin/one_query.sh $label rall $q 2
  echo "v22 $label q$q rc=$? $(date +%T)" >> $R/runs/s6r3/status.txt
done
