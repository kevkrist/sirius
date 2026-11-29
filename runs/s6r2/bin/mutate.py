#!/usr/bin/env python3
"""mutate.py <M1..M6> apply|revert : review-only mutations in wt-review-s6-r2."""
import sys
W='/opt/dlami/nvme/dfperf/wt-review-s6-r2/'
M={
 'M1':('src/op/early_probe_activation.hpp',
       "inline constexpr std::size_t build_copies = 2;",
       "inline constexpr std::size_t build_copies = 1;"),
 'M2':('src/op/early_probe_activation.cpp',
       ".build_layout_complete = routed && routed->input_routed(),",
       ".build_layout_complete = routed.has_value(),"),
 'M3':('src/op/sirius_physical_partition.cpp',
       """  {
    std::scoped_lock guard(_routing_mutex);
    auto& routed = _routing.bytes_per_destination;
    if (routed.size() < count) { routed.resize(count, 0); }
    for (std::size_t i = 0; i < batches.size(); ++i) {
      routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
    }
  }
  for (std::size_t i = 0; i < batches.size(); ++i) {
    for (auto const& next : next_port_after_sink) {
      next.next_operator->push_data_batch_partitioned(
        next.next_operator_port_name, batches[i], destinations[i]);
    }
  }
  std::scoped_lock guard(_routing_mutex);
  ++_routing.routed_inputs;
""",
       """  for (std::size_t i = 0; i < batches.size(); ++i) {
    for (auto const& next : next_port_after_sink) {
      next.next_operator->push_data_batch_partitioned(
        next.next_operator_port_name, batches[i], destinations[i]);
    }
  }
  std::scoped_lock guard(_routing_mutex);
  auto& routed = _routing.bytes_per_destination;
  if (routed.size() < count) { routed.resize(count, 0); }
  for (std::size_t i = 0; i < batches.size(); ++i) {
    routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
  }
  ++_routing.routed_inputs;
"""),
 'M4':('src/op/sirius_physical_partition.cpp',
       """      routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
    }
  }
""",
       """      routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
    }
    ++_routing.routed_inputs;
    --_routing.routed_inputs_mutation_guard;
  }
"""),
 'M5':('src/op/sirius_physical_partition.cpp',
       """    std::scoped_lock guard(_routing_mutex);
    ++_routing.claimed_inputs;
""",
       """    std::scoped_lock guard(_routing_mutex);
    /* M5: claim not counted */
"""),
 'M6':('src/op/sirius_physical_partition.cpp',
       "std::vector<std::size_t> sizes(batches.size(), std::numeric_limits<std::size_t>::max());",
       "std::vector<std::size_t> sizes(batches.size(), 0);"),
}
# M4: routed_inputs counted before the pushes (and not again after).
M['M4']=('src/op/sirius_physical_partition.cpp',
 """      routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
    }
  }
  for (std::size_t i = 0; i < batches.size(); ++i) {
    for (auto const& next : next_port_after_sink) {
      next.next_operator->push_data_batch_partitioned(
        next.next_operator_port_name, batches[i], destinations[i]);
    }
  }
  std::scoped_lock guard(_routing_mutex);
  ++_routing.routed_inputs;
""",
 """      routed[destinations[i]] = memory::saturating_add(routed[destinations[i]], sizes[i]);
    }
    ++_routing.routed_inputs;
  }
  for (std::size_t i = 0; i < batches.size(); ++i) {
    for (auto const& next : next_port_after_sink) {
      next.next_operator->push_data_batch_partitioned(
        next.next_operator_port_name, batches[i], destinations[i]);
    }
  }
""")
name,act=sys.argv[1],sys.argv[2]
f,a,b=M[name]
s=open(W+f).read()
if act=='apply':
    assert s.count(a)==1,(name,'anchor'); s=s.replace(a,b)
else:
    assert s.count(b)==1,(name,'mutant'); s=s.replace(b,a)
open(W+f,'w').write(s); print(name,act,'ok')
