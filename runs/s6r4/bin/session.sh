#!/bin/bash
# Usage: session.sh <tag> <iters> <order> <q> [<q> ...]
# <order>: comma list of arms run back to back in ONE lock hold per query (fresh process each),
#   e.g. base,all,filter,off,off,filter,all,base. Output $R/runs/s6r4/<tag>_<arm><n>/ (n = 1st, 2nd.. occurrence).
tag=$1; iters=$2; order=$3; shift 3
R=/opt/dlami/nvme/dfperf; B=$R/runs/s6r4/bin
for q in "$@"; do
  flock $R/machine.lock bash -c "
    declare -A seen
    for arm in ${order//,/ }; do
      seen[\$arm]=\$(( \${seen[\$arm]:-0} + 1 ))
      $B/one_query.sh ${tag}_\${arm}\${seen[\$arm]} \$arm $q $iters
    done"
  echo "session $tag q$q done $(date +%T)" >> $R/runs/s6r4/blocks.txt
done
