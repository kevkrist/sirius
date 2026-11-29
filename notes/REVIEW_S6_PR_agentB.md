# REVIEW S6 agentB (memory admission) - progress log
- scripts: runs/s6r/bin/one_query.sh (copy of dev script; out -> runs/s6r/<label>, telemetry -> telemetry/s6r_raw)
- configs: runs/s6r/pressure/test_config_{20g,16g,12g,stop05}.yaml (TEST only)
label=stop05_allset arm=allset q=3 rc=0 22:27:56
label=stop05_off arm=off q=3 rc=0 22:50:26
- 22:27 stop05_allset q3: join 15 closed verdict=memory_refused evaluations=4 (log runs/s6r/stop05_allset/tpch_20261128_222734_default_gpu_iter3_q3/log_dir), md5 1006f63e = stop05_off
- 01:53:46 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_allset allset 9 5 rc=0 out=runs/s6r/b20g_allset
- 01:54:28 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_off off 9 5 rc=0 out=runs/s6r/b20g_off
- 01:54:54 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_off off 18 5 rc=0 out=runs/s6r/b20g_off
- 01:55:20 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_allset allset 18 5 rc=0 out=runs/s6r/b20g_allset
- 01:55:42 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_allset allset 3 5 rc=0 out=runs/s6r/b20g_allset
- 01:56:04 CFG=/opt/dlami/nvme/dfperf/runs/s6r/pressure/test_config_20g.yaml one_query.sh b20g_off off 3 5 rc=0 out=runs/s6r/b20g_off
- 01:56:04 group 20g done
