#!/bin/bash
# agentB: b_pressure.sh <cfgtag> <iters> <q...> : TEST pressure differential, same binary (wt-s6), arms allset/off, one lock hold per process.
R=/opt/dlami/nvme/dfperf; tag=$1; iters=$2; shift 2
export CFG=$R/runs/s6r/pressure/test_config_$tag.yaml
for q in "$@"; do for arm in allset off; do
  flock $R/machine.lock $R/runs/s6r/bin/one_query.sh b${tag}_$arm $arm $q $iters; rc=$?
  echo "- $(date +%T) CFG=$CFG flock one_query.sh b${tag}_$arm $arm $q $iters rc=$rc log=runs/s6r/b${tag}_$arm" >> $R/notes/REVIEW_S6_PR_agentB.md
done; done
