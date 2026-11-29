#!/usr/bin/env python3
"""apply_r3dbg.py <worktree>: temporary read-only [r3_dbg] logging for the charge validation (never committed):
per build partition the routing record's bytes and rows and the charged demand at the Memory Admission reading, and
per BUILD_PROBE hash-table build the bytes of the build batch and what the build task's stream kept for the table
(the hash-join part is the round-2 reviewer's instrumentation, runs/s6r2/bin/apply_dbg.py)."""
import sys
W=sys.argv[1].rstrip('/')+'/'
p=W+'src/op/early_probe_activation.cpp'
s=open(p).read()
a="""    charge_build_partition(demand, gpu_ids, placed_on, partition_demand[partition]);
"""
b=a+"""    SIRIUS_LOG_INFO("[r3_dbg] route join {} partition {} placed_on {} demand {}",
                    _wiring.join_id,
                    partition,
                    placed_on.value_or(-1),
                    partition_demand[partition]);
"""
assert a in s; s=s.replace(a,b)
a="""    inputs.memory_admitted = memory_admitted(placement, partition_demand);
"""
b="""    for (std::size_t r3_p = 0; r3_p < routed->destinations.size(); ++r3_p) {
      SIRIUS_LOG_INFO("[r3_dbg] record join {} partition {} bytes {} rows {}",
                      _wiring.join_id,
                      r3_p,
                      routed->destinations[r3_p].bytes,
                      routed->destinations[r3_p].rows);
    }
"""+a
assert a in s; s=s.replace(a,b)
open(p,'w').write(s)

p=W+'src/op/sirius_physical_hash_join.cpp'
s=open(p).read()
src=open('/opt/dlami/nvme/dfperf/runs/s6r2/bin/apply_dbg.py').read()
part=src[src.index("p=W+'src/op/sirius_physical_hash_join.cpp'"):src.index('print("applied")')]
exec(part.split("s=open(p).read()",1)[1].rsplit("open(p,'w').write(s)",1)[0])
s=s.replace('[r2_dbg] build join','[r3_dbg] build join')
open(p,'w').write(s)
print("applied")
