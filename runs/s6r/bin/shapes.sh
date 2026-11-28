#!/bin/bash
# Usage (under the machine lock): shapes.sh <arm> [shapes.py args: pinned nointerrupt noconcurrent only=..]
#   arm = base | all | filter | off | cpu ; env SUFFIX to name the output dir, TIMEOUT (default 240 s)
set -u
arm=$1; shift
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache
export SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit TMPDIR=$R/tmp
export SIRIUS_CONFIG_FILE=${CFG:-/home/ubuntu/sirius/specific_config.yaml}
export DATA=$R/data/tpch_parquet_sf1000 PATH=$R/pixi-new:$PATH
V=$R/runs/s6; out=$R/runs/s6r/shapes/$arm${SUFFIX:-}; mkdir -p $out/log
export SIRIUS_LOG_DIR=$out/log SIRIUS_LOG_LEVEL=${SIRIUS_LOG_LEVEL:-info}
TEL=/home/ubuntu/sirius/results/telemetry
before=$(mktemp); ls -1 $TEL | sort > $before
unset SIRIUS_PRE_SQL SIRIUS_ENABLE_TEST_OPTIONS
extra=
case $arm in
  base) REPO=$R/wt-stack ;;
  cpu)  REPO=$R/wt-stack; extra=cpu ;;
  all)  REPO=$R/wt-s6 ;;
  filter) REPO=$R/wt-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'filter_joins'" ;;
  off)  REPO=$R/wt-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'off'" ;;
  rall) REPO=$R/wt-review-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'all_joins'" ;;
  roff) REPO=$R/wt-review-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'off'" ;;
  *) echo "unknown arm"; exit 9 ;;
esac
cd $REPO
pixi run python $V/bin/shapes.py $out/results.jsonl ${TIMEOUT:-240} $extra "$@" > $out/stdout.txt 2>&1
rc=$?
mkdir -p $R/telemetry/s6r_shapes_$arm${SUFFIX:-}
ls -1 $TEL | sort | comm -13 $before - | while read d; do mv $TEL/$d $R/telemetry/s6r_shapes_$arm${SUFFIX:-}/; done
rm -f $before
echo "arm=$arm rc=$rc $(date +%T)" >> $out/status.txt
exit $rc
