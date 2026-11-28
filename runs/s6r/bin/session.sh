#!/bin/bash
# Usage: session.sh <tag> <iters> <q> ...   ABBA (allset,off,off,allset) on even index, BAAB on odd; one lock hold per query.
tag=$1; iters=$2; shift 2
R=/opt/dlami/nvme/dfperf; B=$R/runs/s6r/bin; i=${START:-0}
for q in "$@"; do
  if (( i % 2 == 0 )); then order="allset off off allset"; else order="off allset allset off"; fi; i=$((i+1))
  flock $R/machine.lock bash -c "
    declare -A seen
    for arm in $order; do
      seen[\$arm]=\$(( \${seen[\$arm]:-0} + 1 ))
      $B/one_query.sh ${tag}_\${arm}\${seen[\$arm]} \$arm $q $iters
    done"
  echo "session $tag q$q order=[$order] done $(date +%T)" >> $R/runs/s6r/blocks.txt
done
