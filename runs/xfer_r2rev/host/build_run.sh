#!/bin/bash
# Usage: build_run.sh  (machine lock per variant; short). Real src/memory/host_or.cpp of wt-xfer (e7c52e04) + stubs for logging / startup affinity.
R=/opt/dlami/nvme/dfperf; V=$R/runs/xfer_r2rev/host; S=$R/wt-xfer/src; cd $V
CXX=${CXX:-g++}
for variant in "tsan:-fsanitize=thread" "asan:-fsanitize=address,undefined -fno-sanitize-recover=undefined" "plain:"; do
  name=${variant%%:*}; flags=${variant#*:}
  flock $R/machine.lock bash -c "$CXX -std=c++20 -O2 -g $flags -I stub -I $S -pthread probe.cpp $S/memory/host_or.cpp -o probe_$name > build_$name.log 2>&1; echo build rc=\$? >> build_$name.log;
    for mode in ok violate throw; do TSAN_OPTIONS='halt_on_error=0 second_deadlock_stack=1' ASAN_OPTIONS=detect_leaks=1 timeout 1200 ./probe_$name \$mode > run_${name}_\$mode.log 2>&1; echo run rc=\$? >> run_${name}_\$mode.log; done"
done
