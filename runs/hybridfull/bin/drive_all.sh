#!/bin/bash
# drive_all.sh : block m2 without a time budget (run detached: setsid nohup). Resumable through m2.progress (chunk.sh).
# Appends one checkpoint line per query to notes/HYBRID_FULL.md. Refuses to run twice.
R=/opt/dlami/nvme/dfperf; B=$R/runs/hybridfull/bin
exec 9> $R/runs/hybridfull/m2.driver.lock; flock -n 9 || { echo "driver already running"; exit 1; }
ARMS="T S X HX HXF EX EHX EHXF"
for q in 3 5 8 9 16 21 2 12 22 4 7 10 11 17 18 19 20; do
  grep -q "^q$q done" $R/runs/hybridfull/m2.progress 2>/dev/null && continue
  $B/chunk.sh m2 7 "$ARMS" $q
  bad=$(cat $R/runs/hybridfull/m2_*/status.txt | grep -vc "rc=0 ")
  echo "- $(date +%H:%M) m2 q$q done ($(grep -c . $R/runs/hybridfull/m2.progress)/17 queries; non-zero rc so far: $bad). Resume: setsid nohup bin/drive_all.sh" >> $R/notes/HYBRID_FULL.md
done
echo "ALLDONE $(date +%T)" >> $R/runs/hybridfull/m2.progress
