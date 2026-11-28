#!/bin/bash
# Usage: abba.sh <tag> <iters> "<arms>" <q> ...  ; per query ONE lock hold: arms forward (<tag>_<arm>_a) then reversed (_b)
# = palindromic order A B .. H H .. B A.
tag=$1; iters=$2; arms=$3; shift 3
B=/opt/dlami/nvme/dfperf/runs/hybridfull/bin; R=/opt/dlami/nvme/dfperf
rev=$(echo $arms | tr ' ' '\n' | tac | tr '\n' ' ')
for q in "$@"; do
  flock $R/machine.lock bash -c "for a in $arms; do $B/arm.sh \$a ${tag}_\${a}_a $q $iters; done; for a in $rev; do $B/arm.sh \$a ${tag}_\${a}_b $q $iters; done"
  echo "q$q done $(date +%T)" >> $R/runs/hybridfull/$tag.progress
done
