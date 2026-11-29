#!/bin/bash
# Part A gates, in order; each step appends to runs/xfer_r3/logs/chain.txt. Usage: chainA.sh <step...>  (maketest | timing | walk | id <q...>)
R=/opt/dlami/nvme/dfperf; B=$R/runs/xfer_r3/bin; L=$R/runs/xfer_r3/logs
for step in "$1"; do
  case $step in
    maketest) $B/maketest.sh wt-xfer ;;
    timing) $R/runs/xfer_rr/bin/abba_q.sh t3 main=wt-main xfer=wt-xfer abba 9 21 7 10 6 ;;
    walk) $B/percommit.sh prod/xfer-main ${2:-1} ;;
    id) shift; $R/runs/xfer_rr/bin/abba_q.sh id3 main=wt-main xfer=wt-xfer ab 2 "$@" ;;
  esac
  echo "chain $step done $(date +%T)" >> $L/chain.txt
done
