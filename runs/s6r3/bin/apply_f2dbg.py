# Temporary read-only logging for F2 (applied to wt-review-s6-r2 only): per-column layout of each
# build batch at the PARTITION sink and at the hash-table build.
W='/opt/dlami/nvme/dfperf/wt-review-s6-r2/'
p=W+'src/op/sirius_physical_partition.cpp'
s=open(p).read()
a='''void sirius_physical_partition::sink(operator_data const& input_data, ::cuda::stream_ref)
{'''
b='''std::string r3_describe(cucascade::idata_representation const* data)
{
  if (data == nullptr) { return "null"; }
  auto const* gpu = dynamic_cast<cucascade::gpu_table_representation const*>(data);
  if (gpu == nullptr) { return "not_gpu_table size=" + std::to_string(data->get_size_in_bytes()); }
  auto const view = gpu->get_table_view();
  std::string out = "rows=" + std::to_string(view.num_rows()) +
                    " recorded=" + std::to_string(data->get_uncompressed_data_size_in_bytes()) +
                    " cols=[";
  for (auto const& col : view) {
    out += std::to_string(static_cast<int>(col.type().id())) + ":" +
           std::to_string(col.head<std::uint8_t>() != nullptr
                            ? reinterpret_cast<std::uintptr_t>(col.head<std::uint8_t>()) % 1000003
                            : 0) +
           ":off" + std::to_string(col.offset()) + ":nm" + std::to_string(col.nullable()) +
           ":ch" + std::to_string(col.num_children()) + " ";
  }
  return out + "]";
}

void sirius_physical_partition::sink(operator_data const& input_data, ::cuda::stream_ref)
{'''
assert a in s; s=s.replace(a,b)
a='''      sizes[i] = data->get_uncompressed_data_size_in_bytes();
'''
b=a+'''      SIRIUS_LOG_INFO("[r3_dbg] sink partition_op {} dest {} {}", get_operator_id(), destinations[i], r3_describe(data));
'''
assert a in s; s=s.replace(a,b)
open(p,'w').write(s)
p=W+'src/op/sirius_physical_hash_join.cpp'
s=open(p).read()
a='''        SIRIUS_LOG_INFO(
          "[r2_dbg] build join {} partition {} gpu {} placed_on {} build_decoded_bytes {} "'''
b='''        SIRIUS_LOG_INFO("[r3_dbg] build join {} partition {} {}", this->get_operator_id(), partition, r3_describe(build_batch_ro.get_data()));
'''+a
assert a in s; s=s.replace(a,b)
a='''namespace sirius {\nnamespace op {\n'''
assert s.count(a)>=1
i=s.index(a)
s=s[:i]+'namespace sirius::op { std::string r3_describe(cucascade::idata_representation const* data); }\n'+s[i:]
open(p,'w').write(s)
