# REVIEW S6 agentB (memory admission) - progress log
- scripts: runs/s6r/bin/one_query.sh (copy of dev script; out -> runs/s6r/<label>, telemetry -> telemetry/s6r_raw)
- configs: runs/s6r/pressure/test_config_{20g,16g,12g,stop05}.yaml (TEST only)
label=stop05_allset arm=allset q=3 rc=0 22:27:56
label=stop05_off arm=off q=3 rc=0 22:50:26
