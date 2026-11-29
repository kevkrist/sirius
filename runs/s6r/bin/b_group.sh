#!/bin/bash
# agentB: b_group.sh <cfgtag> <iters> <q...> ; caller holds machine.lock for the whole (small) group. TEST configs only.
R=/opt/dlami/nvme/dfperf; tag=$1; iters=$2; shift 2
export CFG=$R/runs/s6r/pressure/test_config_$tag.yaml
i=0
for q in "$@"; do
  if [ $((i % 2)) = 0 ]; then arms="allset off"; else arms="off allset"; fi; i=$((i+1))
  for arm in $arms; do
    $R/runs/s6r/bin/one_query.sh b${tag}_$arm $arm $q $iters; rc=$?
    echo "- $(date +%T) CFG=$CFG one_query.sh b${tag}_$arm $arm $q $iters rc=$rc out=runs/s6r/b${tag}_$arm" >> $R/notes/REVIEW_S6_PR_agentB.md
  done
done
echo "- $(date +%T) group $tag done" >> $R/notes/REVIEW_S6_PR_agentB.md
touch $R/runs/s6r/out/b_${tag}.done
