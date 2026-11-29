#!/usr/bin/env python3
# Review-only logging (read-only): [r2_dbg] lines for the routing record at the Memory Admission
# reading and for each BUILD_PROBE hash-table build. Applied to wt-review-s6-r2 only.
import sys
W='/opt/dlami/nvme/dfperf/wt-review-s6-r2/'
p=W+'src/op/early_probe_activation.cpp'
s=open(p).read()
a="""    charge_build_bytes(demand, gpu_ids, placed_on, routed_bytes[partition]);
"""
b="""    charge_build_bytes(demand, gpu_ids, placed_on, routed_bytes[partition]);
    SIRIUS_LOG_INFO("[r2_dbg] route join {} partition {} placed_on {} routed_bytes {}",
                    _wiring.join_id,
                    partition,
                    placed_on.value_or(-1),
                    routed_bytes[partition]);
"""
assert a in s; s=s.replace(a,b)
a="""  if (auto const decider = deciding_gpu(headroom, demand)) {
"""
b="""  for (std::size_t index = 0; index < gpu_count; ++index) {
    SIRIUS_LOG_INFO("[r2_dbg] reading join {} gpu {} used {} stop {} capacity {} demand {}",
                    _wiring.join_id,
                    gpu_ids[index],
                    headroom[index].used_bytes,
                    headroom[index].stop_threshold_bytes,
                    _wiring.spaces[index].capacity_bytes,
                    demand[index]);
  }
  if (auto const decider = deciding_gpu(headroom, demand)) {
"""
assert a in s; s=s.replace(a,b)
a="""  return decide_activation(inputs);
}

bool early_probe_activation::memory_admitted"""
b="""  if (routed && !inputs.build_layout_complete) {
    SIRIUS_LOG_INFO("[r2_dbg] unrouted join {} claimed {} routed {}",
                    _wiring.join_id,
                    routed->claimed_inputs,
                    routed->routed_inputs);
  }
  return decide_activation(inputs);
}

bool early_probe_activation::memory_admitted"""
assert a in s; s=s.replace(a,b)
open(p,'w').write(s)

p=W+'src/op/sirius_physical_hash_join.cpp'
s=open(p).read()
a="""      auto const& build_batch_ro = input_batches[1];
      auto build_keys_result =
        prepare_join_keys(build_batch_ro, right_key_col_indices, _hash_key_types, stream);
"""
b="""      auto const& build_batch_ro = input_batches[1];
      auto* const r2_ms = build_batch_ro.get_memory_space();
      auto* const r2_mr =
        r2_ms != nullptr && r2_ms->get_tier() == cucascade::memory::Tier::GPU
          ? r2_ms->get_memory_resource_of<cucascade::memory::Tier::GPU>()
          : nullptr;
      auto const r2_before = r2_mr != nullptr ? r2_mr->get_allocated_bytes(stream) : 0;
      auto const r2_peak_before = r2_mr != nullptr ? r2_mr->get_peak_allocated_bytes(stream) : 0;
      auto const r2_used_before =
        r2_ms != nullptr ? r2_mr != nullptr ? r2_mr->get_total_allocated_bytes() : 0 : 0;
      auto build_keys_result =
        prepare_join_keys(build_batch_ro, right_key_col_indices, _hash_key_types, stream);
"""
assert a in s; s=s.replace(a,b)
a="""        stream.sync();  // Ensure the hash table is fully built before we allow any probe
                        // batches to proceed.
        if (filtered_table) {
"""
b="""        stream.sync();  // Ensure the hash table is fully built before we allow any probe
                        // batches to proceed.
        SIRIUS_LOG_INFO(
          "[r2_dbg] build join {} partition {} gpu {} placed_on {} build_decoded_bytes {} "
          "build_rows {} kind {} join_type {} stream_alloc_before {} stream_alloc_after {} "
          "stream_peak_before {} stream_peak_after {} gpu_total_before {} gpu_total_after {}",
          this->get_operator_id(),
          partition,
          r2_ms != nullptr ? r2_ms->get_device_id() : -1,
          placement() ? placement()->device_for(partition).value_or(-1) : -2,
          build_batch_ro.get_data() != nullptr
            ? build_batch_ro.get_data()->get_uncompressed_data_size_in_bytes()
            : 0,
          build_keys.num_rows(),
          filtered_table ? "filtered" : slot.distinct_hash_table ? "distinct" : "hash",
          duckdb::JoinTypeToString(join_type),
          r2_before,
          r2_mr != nullptr ? r2_mr->get_allocated_bytes(stream) : 0,
          r2_peak_before,
          r2_mr != nullptr ? r2_mr->get_peak_allocated_bytes(stream) : 0,
          r2_used_before,
          r2_mr != nullptr ? r2_mr->get_total_allocated_bytes() : 0);
        if (filtered_table) {
"""
assert a in s; s=s.replace(a,b)
open(p,'w').write(s)
print("applied")
