#!/bin/bash
# pgroup.sh <prefix> <iters> <cfgtag,...> <q,...>: all_joins and off arms on TEST configs (never the benchmark config);
# one lock hold per (config, query), both arms back to back. Output runs/s6r3/<prefix><tag>_<arm>/.
R=/opt/dlami/nvme/dfperf; prefix=$1; iters=$2; tags=${3//,/ }; qs=${4//,/ }
for tag in $tags; do for q in $qs; do
  cfg=$R/runs/s6r/pressure/test_config_$tag.yaml
  flock $R/machine.lock bash -c "CFG=$cfg timeout 1500 $R/runs/s6r3/bin/one_query.sh ${prefix}${tag}_allset allset $q $iters; echo \"pgroup $prefix $tag q$q allset rc=\$? \$(date +%T)\" >> $R/runs/s6r3/status.txt; CFG=$cfg timeout 1500 $R/runs/s6r3/bin/one_query.sh ${prefix}${tag}_off off $q $iters; echo \"pgroup $prefix $tag q$q off rc=\$? \$(date +%T)\" >> $R/runs/s6r3/status.txt"
done; done
