#!/bin/bash
R=/opt/dlami/nvme/dfperf
for m in M1 M2 M3 M4 M5 M6; do
  f=$R/runs/s6r2/logs/mut_${m}_author.log; g=$R/runs/s6r2/logs/mut_${m}_probes.log
  [ -f $f ] || continue
  echo "$m: PR tests failing assertions: $(grep -h 'FAILED:' -B0 $f | wc -l) [$(grep -h '\.cpp:[0-9]*: FAILED' $f | grep -v test_review_s6_r2 | sed 's#.*/##; s/: FAILED://' | sort -u | tr '\n' ' ')] probes: [$(cat $f $g 2>/dev/null | grep -h 'test_review_s6_r2.cpp:[0-9]*: FAILED' | sed 's#.*/##; s/: FAILED://' | sort -u | tr '\n' ' ')]"
done
