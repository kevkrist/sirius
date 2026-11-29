#!/bin/bash
# pgroup.sh <prefix> <iters> <cfgtag,...> <q,...>: all_joins arm on TEST configs; one lock hold per query.
R=/opt/dlami/nvme/dfperf; prefix=$1; iters=$2; tags=${3//,/ }; qs=${4//,/ }
for tag in $tags; do for q in $qs; do
  CFG=$R/runs/s6r/pressure/test_config_$tag.yaml flock $R/machine.lock $R/runs/s6m/bin/one_query.sh ${prefix}${tag}_allset allset $q $iters
  echo "pgroup $prefix $tag q$q rc=$? $(date +%T)" >> $R/runs/s6m/status.txt
done; done
