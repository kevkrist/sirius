#!/bin/bash
# Usage: build_run.sh   (takes the machine lock for the compile+run of each variant; short)
R=/opt/dlami/nvme/dfperf; V=$R/runs/review_xfer/host; S=$R/wt-xfer/src; cd $V
CXX=${CXX:-g++}
for variant in "tsan:-fsanitize=thread" "asan:-fsanitize=address,undefined -fno-sanitize-recover=undefined" "plain:"; do
  name=${variant%%:*}; flags=${variant#*:}
  flock $R/machine.lock bash -c "$CXX -std=c++20 -O2 -g $flags -I stub -I $S -pthread host_probe.cpp $S/memory/host_or.cpp -o probe_$name > build_$name.log 2>&1; echo build rc=\$? >> build_$name.log;
    TSAN_OPTIONS='halt_on_error=0 second_deadlock_stack=1' ASAN_OPTIONS=detect_leaks=1 timeout 900 ./probe_$name > run_$name.log 2>&1; echo run rc=\$? >> run_$name.log"
done
