#!/bin/bash
# mutants.sh M1 M2 ...: for each mutation: apply, build sirius_unittest, run the PR's tests and the probes, revert.
. /opt/dlami/nvme/dfperf/runs/s6r2/bin/env.sh
W=$R/wt-review-s6-r2
for m in "$@"; do
  python3 $R/runs/s6r2/bin/mutate.py $m apply || { echo "- mutant $m could not be applied" >> $R/runs/s6r2/status.txt; continue; }
  $R/runs/s6r2/bin/build.sh mut_$m BUILD_TARGETS=sirius_unittest; brc=$?
  if [ $brc = 0 ]; then
    cd $W && flock $R/machine.lock timeout 1200 pixi run build/release/test/cpp/sirius_unittest "[early_probe],[routing_record]" > $R/runs/s6r2/logs/mut_${m}_author.log 2>&1; a=$?
    cd $W && flock $R/machine.lock timeout 1200 pixi run build/release/test/cpp/sirius_unittest "[review_s6_r2]~[build_charge]~[record_cost]" > $R/runs/s6r2/logs/mut_${m}_probes.log 2>&1; p=$?
    echo "- $(date +%T) mutant $m build=0 PR tests rc=$a [$(grep -E 'test cases:|All tests passed' $R/runs/s6r2/logs/mut_${m}_author.log | tail -1)] probes rc=$p [$(grep -E 'test cases:|All tests passed' $R/runs/s6r2/logs/mut_${m}_probes.log | tail -1)]" >> $R/runs/s6r2/status.txt
  else
    echo "- $(date +%T) mutant $m build rc=$brc" >> $R/runs/s6r2/status.txt
  fi
  python3 $R/runs/s6r2/bin/mutate.py $m revert
done
$R/runs/s6r2/bin/build.sh mut_restore BUILD_TARGETS=sirius_unittest
echo "- $(date +%T) mutants [$*] done, tree restored: $(cd $W && git status --short | tr '\n' ' ')" >> $R/runs/s6r2/status.txt
