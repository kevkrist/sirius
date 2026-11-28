#!/bin/bash
# probe_tpch.sh <q...>: review binary, roff then rall, 3 iterations each, one lock hold per query.
R=/opt/dlami/nvme/dfperf; B=$R/runs/s6r/bin
for q in "$@"; do
  flock $R/machine.lock bash -c "$B/one_query.sh p2_roff roff $q 3; $B/one_query.sh p2_rall rall $q 3"
done
