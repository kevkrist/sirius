#!/bin/bash
# heads.sh: at the 2570 head and then the 2569 head in $R/wt-stack3: build, pre-commit from prod/xfer-main, the stack's
# unit tag set and the CUDA fault set; one lock hold each. Leaves wt-stack3 built at the 2569 head.
# Result lines: $R/logs/s4heads.txt ; logs $R/logs/s4head_<pr>_{build,precommit,unit,fault}.log
R=/opt/dlami/nvme/dfperf; w=wt-stack3
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache TMPDIR=$R/tmp
export PATH=$R/pixi-new:$PATH
U="[dynamic_filter]~[cuda_status_fault]~[.],[device_transfer],[publisher],[construction_plan],[physical_partition],[build_filter],[in_task_publication],[pool_peer_access],[peer_islands],[host_or],[union_plan]"
cd $R/$w || exit 2
for pr in 2570 2569; do
  grep -q "^$pr .*fault=0" $R/logs/s4heads.txt 2>/dev/null && [ $pr = 2570 ] && continue
  git checkout -q --detach prod/stack4-$pr-on-xfer || exit 3
  L=$R/logs/s4head_$pr
  flock $R/machine.lock pixi run make release BUILD_TARGETS="sirius_library sirius_unittest sirius_cuda_fault_test" > ${L}_build.log 2>&1; b=$?
  flock $R/machine.lock $R/runs/xfer_rr/bin/pc.sh $w run --from-ref prod/xfer-main --to-ref HEAD > ${L}_precommit.log 2>&1; p=$?
  git diff --quiet || p="$p(files modified)"
  flock $R/machine.lock timeout 2400 pixi run build/release/test/cpp/sirius_unittest "$U" > ${L}_unit.log 2>&1; u=$?
  flock $R/machine.lock timeout 1500 pixi run build/release/test/cpp/sirius_cuda_fault_test "[cuda_status_fault]~[.]" > ${L}_fault.log 2>&1; f=$?
  echo "$pr $(git rev-parse --short=8 HEAD) build=$b precommit=$p unit=$u [$(grep -E 'All tests passed|test cases:' ${L}_unit.log | tail -1)] fault=$f [$(grep -E 'All tests passed|test cases:' ${L}_fault.log | tail -1)] $(date +%T)" | tee -a $R/logs/s4heads.txt
done
