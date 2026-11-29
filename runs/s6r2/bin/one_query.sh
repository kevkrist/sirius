#!/bin/bash
# Usage: one_query.sh <label> <arm> <qnum> <iterations>   (env: SIRIUS_LOG_LEVEL, CFG to override the config for TEST runs)
# Arms: base = wt-stack binary (prod/stack-2570-on-xfer); all = wt-s6 default; filter / off = wt-s6 + internal mode setting.
# MUST run under flock /opt/dlami/nvme/dfperf/machine.lock (directly or through a wrapping script).
set -u
label=$1; arm=$2; q=$3; iters=$4
export R=/opt/dlami/nvme/dfperf
export PIXI_CACHE_DIR=$R/cache/pixi RATTLER_CACHE_DIR=$R/cache/rattler SCCACHE_DIR=$R/cache/sccache
export SIMPATICO_JIT_CACHE_DIR=$R/cache/simpatico_jit TMPDIR=$R/tmp
export SIRIUS_CONFIG_FILE=${CFG:-/home/ubuntu/sirius/specific_config.yaml}
export PATH=$R/pixi-new:$PATH
unset SIRIUS_PRE_SQL SIRIUS_ENABLE_TEST_OPTIONS
case $arm in
  base)   REPO=$R/wt-stack ;;
  all)    REPO=$R/wt-s6 ;;
  filter) REPO=$R/wt-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'filter_joins';" ;;
  off)    REPO=$R/wt-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'off';" ;;
  allset) REPO=$R/wt-s6; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'all_joins';" ;;
  rall)   REPO=$R/wt-review-s6-r2; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'all_joins';" ;;
  roff)   REPO=$R/wt-review-s6-r2; export SIRIUS_ENABLE_TEST_OPTIONS=1 SIRIUS_PRE_SQL="SET sirius_test_early_probe_activation = 'off';" ;;
  *) echo "unknown arm $arm"; exit 9 ;;
esac
DATA=$R/data/tpch_parquet_sf1000; SF=1000
if [ -z "${CFG:-}" ]; then TEL=${TEL:-/home/ubuntu/sirius/results/telemetry}; else TEL=${TEL:-$R/telemetry/s6r_raw}; fi  # benchmark config writes Quent to the home dir; moved below
out=$R/runs/s6r2/$label; mkdir -p $out $TMPDIR
before=$(mktemp); ls -1 $TEL | sort > $before
cd $REPO
pixi run python test/tpch_performance/performance_test.py \
  --input $DATA --scale-factor $SF --data-source parquet --engine gpu \
  --config $SIRIUS_CONFIG_FILE --iterations $iters --queries $q \
  --pin host \
  --compression-plan-dir /home/ubuntu/sirius/src/compression/simpatico_codegen/plans/tpch_sf1000 \
  --output $out --name q$q > $out/q$q.stdout 2>&1
rc=$?
mkdir -p $R/telemetry/s6r2_$label/q$q
ls -1 $TEL | sort | comm -13 $before - | while read d; do mv $TEL/$d $R/telemetry/s6r2_$label/q$q/; done
rm -f $before
echo "label=$label arm=$arm q=$q rc=$rc $(date +%T)" >> $out/status.txt
exit $rc
