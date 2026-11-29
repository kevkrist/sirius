#!/bin/bash
N=/opt/dlami/nvme/dfperf/notes/REVIEW_TRANSFER_PR_R2.md
grep "^- MUT" $N | sed 's/unit rc=\([0-9]*\) ([^)]*) fault rc=\([0-9]*\) ([^)]*)/u=\1 f=\2/' | cut -c1-420 | tail -${1:-4}
grep "^- run [tal]san\|stack3-2569 [uf]\|runs done" $N | sed 's/log=[^ ]*//' | cut -c1-260 | tail -${2:-4}
date +%T
