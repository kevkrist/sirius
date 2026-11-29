/*
 * Review-only probes for S6 round 2 (routing record / Memory Admission). Not for the PR.
 */

#include "op/early_probe_activation.hpp"
#include "op/sirius_physical_concat.hpp"
#include "op/sirius_physical_hash_join.hpp"
#include "op/sirius_physical_partition.hpp"
#include "operator/early_probe_test_utils.hpp"
#include "operator/operator_test_utils.hpp"
#include "operator/partitioned_join_test_utils.hpp"
#include "pipeline/sirius_pipeline.hpp"
#include "utils/thread_race_test_utils.hpp"

#include <cudf/filling.hpp>
#include <cudf/join/distinct_hash_join.hpp>
#include <cudf/join/filtered_join.hpp>
#include <cudf/join/hash_join.hpp>
#include <cudf/scalar/scalar.hpp>
#include <cudf/table/table_view.hpp>
#include <cudf/utilities/memory_resource.hpp>

#include <rmm/mr/statistics_resource_adaptor.hpp>

#include <catch.hpp>
#include <cucascade/cudf/host_data_representation.hpp>
#include <cucascade/data/data_batch.hpp>
#include <cucascade/data/data_repository.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <numeric>
#include <vector>

namespace {

namespace op = sirius::op;
using cucascade::data_batch;
using cucascade::memory::Tier;
using op::activation_verdict;
using op::partition_layout;
using op::partition_mode;
using op::partition_placement;
using op::routed_operator_data;
using op::sirius_physical_concat;
using op::sirius_physical_operator;
using op::sirius_physical_partition;
using sirius::test::racing_threads;
using sirius::test::early_probe::gpu_fixture;
using sirius::test::early_probe::plan;
using sirius::test::early_probe::wire_join;
using sirius::test::operator_utils::controllable_pipeline;
using sirius::test::operator_utils::default_stream;
using sirius::test::operator_utils::make_numeric_batch;

[[nodiscard]] std::size_t decoded_bytes(data_batch const& batch)
{
  return batch.to_read_only().get_data()->get_uncompressed_data_size_in_bytes();
}

/// A plain router that deposits into a `concat_all` CONCAT (as the PR's routing_fixture).
struct router_fixture {
  std::unique_ptr<sirius::memory::sirius_memory_reservation_manager> manager =
    sirius::test::operator_utils::initialize_memory_manager();
  cucascade::memory::memory_space* gpu        = manager->get_memory_space(Tier::GPU, 0);
  cucascade::memory::memory_space const* host = manager->get_memory_spaces_for_tier(Tier::HOST).front();
  duckdb::vector<sirius::logical_type> types =
    sirius::from_duckdb_vec(duckdb::vector<duckdb::LogicalType>{duckdb::LogicalType::INTEGER});
  sirius_physical_partition router{types, 6, op::partition_spec{{0}}};
  sirius_physical_concat concat{types, 6, true};
  cucascade::shared_data_repository router_input;
  cucascade::shared_data_repository concat_input;
  std::shared_ptr<controllable_pipeline> producer = std::make_shared<controllable_pipeline>(false);

  explicit router_fixture(partition_layout layout)
  {
    auto router_port  = std::make_unique<sirius_physical_operator::port>();
    router_port->type = op::MemoryBarrierType::PARTIAL;
    router_port->repo = &router_input;
    router.add_port("default", std::move(router_port));
    auto concat_port          = std::make_unique<sirius_physical_operator::port>();
    concat_port->type         = op::MemoryBarrierType::PARTIAL;
    concat_port->repo         = &concat_input;
    concat_port->src_pipeline = producer;
    concat.add_port("default", std::move(concat_port));
    router.add_next_port_after_sink({&concat, "default"});
    router.set_fixed_layout(std::move(layout));
  }
};

}  // namespace

// R2-P1: concurrent PARTITION tasks. Claims are serialized (the task-creation lock does that in
// the engine); execute is serialized here because it is not the unit under test; sinks race each
// other and a reader. Oracle: the sum of the decoded sizes of the outputs, computed per thread.
TEST_CASE("review r2: concurrent sinks keep the routing record exact and never behind the repository",
          "[review_s6_r2][routing_record]")
{
  constexpr std::size_t partitions = 4;
  constexpr std::size_t threads    = 8;
  constexpr std::size_t rounds     = 40;
  router_fixture fixture{{partition_mode::hash, partition_placement::unpinned(partitions)}};

  std::mutex creation;  // stands for the pipeline's task-creation lock
  std::vector<std::vector<std::size_t>> expected(threads, std::vector<std::size_t>(partitions, 0));
  std::atomic<std::size_t> done{0};
  std::atomic<std::size_t> behind{0};
  std::atomic<std::size_t> over_claimed{0};
  std::atomic<std::size_t> shrank{0};
  std::atomic<std::size_t> reads{0};

  racing_threads race;
  for (std::size_t t = 0; t < threads; ++t) {
    race.add([&, t] {
      for (std::size_t r = 0; r < rounds; ++r) {
        std::unique_ptr<op::operator_data> output;
        {
          std::scoped_lock guard(creation);
          std::vector<std::int32_t> values(64 + 8 * t + r);
          std::iota(values.begin(), values.end(), static_cast<std::int32_t>(1000 * t + r));
          fixture.router.push_data_batch(
            "default", make_numeric_batch<std::int32_t>(*fixture.gpu, values, cudf::type_id::INT32));
          auto input = fixture.router.get_next_task_input_data();
          if (!input) { std::abort(); }
          output = fixture.router.execute(*input, default_stream());
          auto const& routed = dynamic_cast<routed_operator_data const&>(*output);
          for (std::size_t i = 0; i < routed.destinations().size(); ++i) {
            expected[t][routed.destinations()[i]] += decoded_bytes(*routed.get_data_batches()[i]);
          }
        }
        fixture.router.sink(*output, default_stream());
      }
      done.fetch_add(1, std::memory_order_release);
    });
  }
  race.add([&] {
    std::vector<std::size_t> last(partitions, 0);
    while (done.load(std::memory_order_acquire) != threads) {
      // Repository first, record second: the record must already cover what the repository shows.
      std::vector<std::size_t> shown(partitions, 0);
      for (std::size_t p = 0; p < fixture.concat_input.num_partitions() && p < partitions; ++p) {
        for (auto const id : fixture.concat_input.get_batch_ids(p)) {
          if (auto const batch = fixture.concat_input.get_data_batch_by_id(id, p)) {
            shown[p] += decoded_bytes(*batch);
          }
        }
      }
      auto const record = fixture.router.routing();
      if (record.routed_inputs > record.claimed_inputs) { over_claimed.fetch_add(1); }
      for (std::size_t p = 0; p < partitions; ++p) {
        auto const recorded =
          p < record.bytes_per_destination.size() ? record.bytes_per_destination[p] : 0;
        if (recorded < shown[p]) { behind.fetch_add(1); }
        if (recorded < last[p]) { shrank.fetch_add(1); }
        last[p] = recorded;
      }
      reads.fetch_add(1);
    }
  });
  race.run();

  std::vector<std::size_t> total(partitions, 0);
  for (auto const& per_thread : expected) {
    for (std::size_t p = 0; p < partitions; ++p) {
      total[p] += per_thread[p];
    }
  }
  auto const record = fixture.router.routing();
  CHECK(record.bytes_per_destination == total);
  CHECK(record.claimed_inputs == threads * rounds);
  CHECK(record.routed_inputs == threads * rounds);
  CHECK(behind.load() == 0);
  CHECK(over_claimed.load() == 0);
  CHECK(shrank.load() == 0);
  CHECK(reads.load() > 0);
}

// R2-P2: the join's hint racing PARTITION sinks. All inputs are claimed up front. The whole build
// needs `3 * total`; the GPU is given one byte less (or exactly that). Any reading of a partial
// record would admit the refused case.
TEST_CASE("review r2: a hint racing the build PARTITION's deposits never reads a partial build",
          "[review_s6_r2][early_probe]")
{
  auto const exact_room      = GENERATE(false, true);
  auto const finished_early  = GENERATE(false, true);  // true: pipeline "finished" before the sinks
  constexpr std::size_t count = 48;
  constexpr std::size_t sinks = 4;
  CAPTURE(exact_room, finished_early);

  gpu_fixture gpu;
  plan graph;
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  wired.enter_build_probe();
  wired.route_build_through_partition();

  std::vector<std::shared_ptr<data_batch>> batches;
  std::size_t total = 0;
  for (std::size_t i = 0; i < count; ++i) {
    batches.push_back(gpu.batch(static_cast<cudf::size_type>(1024 + 16 * i)));
    total += decoded_bytes(*batches.back());
  }
  std::vector<std::unique_ptr<op::operator_data>> inputs;
  for (auto const& batch : batches) {
    inputs.push_back(wired.claim_build_input(batch));
  }
  auto const room = exact_room ? 3 * total : 3 * total - 1;
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(gpu.used() + room), &gpu.stats);
  wired.join().dynamic_filter_session().finalize_input();
  if (finished_early) { wired.build_layout->finished = true; }

  std::atomic<std::size_t> next{0};
  std::atomic<std::size_t> sinks_done{0};
  std::atomic<std::size_t> probe_named{0};
  std::atomic<std::size_t> probe_named_before_last_deposit{0};
  racing_threads race;
  for (std::size_t s = 0; s < sinks; ++s) {
    race.add([&] {
      for (auto i = next.fetch_add(1); i < count; i = next.fetch_add(1)) {
        wired.tree.build_partition->sink(routed_operator_data{{batches[i]}, {0}}, default_stream());
      }
      if (sinks_done.fetch_add(1) + 1 == sinks && !finished_early) {
        wired.build_layout->finished = true;
      }
    });
  }
  for (std::size_t h = 0; h < 2; ++h) {
    race.add([&] {
      for (std::size_t spin = 0; spin < 200000; ++spin) {
        auto const all_deposited = sinks_done.load() == sinks;
        auto const hint          = wired.join().get_next_task_hint();
        if (hint && hint->producer == wired.probe_concat) {
          probe_named.fetch_add(1);
          if (!all_deposited && sinks_done.load() != sinks) {
            probe_named_before_last_deposit.fetch_add(1);
          }
        }
        if (all_deposited && spin > 1000) { break; }
      }
    });
  }
  race.run();
  (void)wired.join().get_next_task_hint();

  auto const& latch = wired.join().early_probe_state();
  auto const record = wired.tree.build_partition->routing();
  CHECK(record.claimed_inputs == count);
  CHECK(record.routed_inputs == count);
  REQUIRE(record.bytes_per_destination.size() == 1);
  CHECK(record.bytes_per_destination[0] == total);
  CHECK(latch.activated() == exact_room);
  CHECK(probe_named.load() == (exact_room ? 1u : 0u));
  CHECK_FALSE(latch.armed());
  CHECK(latch.last_verdict() ==
        (exact_room ? activation_verdict::open : activation_verdict::memory_refused));
  // An activation while deposits were outstanding would have used a partial record.
  CHECK(probe_named_before_last_deposit.load() == 0);
}

// R2-P3: a forwarded batch that is not a decoded GPU table (moved to host before its PARTITION
// task deposits it). The record must not be below the decoded GPU size.
TEST_CASE("review r2: a forwarded host-resident batch is recorded at no less than its GPU size",
          "[review_s6_r2][routing_record]")
{
  router_fixture fixture{{partition_mode::broadcast, partition_placement::unpinned(2)}};
  std::vector<std::int32_t> values(1 << 16);
  std::iota(values.begin(), values.end(), 0);
  auto const batch = make_numeric_batch<std::int32_t>(*fixture.gpu, values, cudf::type_id::INT32);
  auto const on_gpu = decoded_bytes(*batch);
  {
    auto const stream = fixture.gpu->acquire_stream();
    auto writable     = batch->to_mutable();
    writable.convert_to<cucascade::host_data_representation>(
      sirius::converter_registry::get(),
      const_cast<cucascade::memory::memory_space*>(fixture.host),
      stream);
    stream.sync();
  }
  REQUIRE(batch->to_read_only().get_memory_space()->get_tier() == Tier::HOST);
  fixture.router.push_data_batch("default", batch);
  auto const input = fixture.router.get_next_task_input_data();
  REQUIRE(input);
  fixture.router.sink(routed_operator_data{{batch, batch}, {0, 1}}, default_stream());
  auto const record = fixture.router.routing();
  std::printf("[r2-p3] gpu_bytes=%zu recorded=%zu,%zu\n",
              on_gpu,
              record.bytes_per_destination.at(0),
              record.bytes_per_destination.at(1));
  CHECK(record.bytes_per_destination.at(0) >= on_gpu);
  CHECK(record.bytes_per_destination.at(1) >= on_gpu);
}

// R2-P4: what one build partition really holds once its hash table exists, against the 3x charge.
// B = decoded bytes of the build rows (what the routing record holds). Charge = 3 B. Real need on
// the GPU: B (the concatenated build, kept for the probe) + the hash table at its peak.
TEST_CASE("review r2: hash table bytes against build_copies for narrow and wide builds",
          "[review_s6_r2][build_charge]")
{
  auto const upstream = cudf::get_current_device_resource_ref();
  rmm::mr::statistics_resource_adaptor stats{upstream};
  auto previous = cudf::set_current_device_resource(rmm::device_async_resource_ref{stats});
  auto const stream = cudf::get_default_stream();
  constexpr cudf::size_type rows = 8 << 20;

  struct shape {
    char const* name;
    cudf::type_id key;
    std::size_t payload_bytes_per_row;
  };
  for (auto const& s : {shape{"int32 key only", cudf::type_id::INT32, 0},
                        shape{"int64 key only", cudf::type_id::INT64, 0},
                        shape{"int64 key + 8 B payload", cudf::type_id::INT64, 8},
                        shape{"int64 key + 24 B payload", cudf::type_id::INT64, 24},
                        shape{"int32 key + 60 B payload", cudf::type_id::INT32, 60}}) {
    std::unique_ptr<cudf::column> keys;
    if (s.key == cudf::type_id::INT32) {
      keys = cudf::sequence(rows, cudf::numeric_scalar<std::int32_t>(0, true, stream), stream);
    } else {
      keys = cudf::sequence(rows, cudf::numeric_scalar<std::int64_t>(0, true, stream), stream);
    }
    auto const key_bytes = static_cast<std::size_t>(rows) * cudf::size_of(keys->type());
    auto const build_bytes = key_bytes + static_cast<std::size_t>(rows) * s.payload_bytes_per_row;
    cudf::table_view const view{{keys->view()}};
    auto const measure = [&](char const* kind, auto&& build) {
      stream.sync();
      stats.push_counters();
      auto const before = stats.get_bytes_counter().value;
      {
        auto table = build();
        stream.sync();
        auto const kept = static_cast<std::size_t>(stats.get_bytes_counter().value - before);
        auto const peak = static_cast<std::size_t>(stats.get_bytes_counter().peak - before);
        auto const charge = 3 * build_bytes;
        auto const need   = build_bytes + peak;  // build kept + hash table at its peak
        std::printf(
          "[r2-p4] %-26s %-20s B=%7.1f MiB table_kept=%7.1f MiB table_peak=%7.1f MiB "
          "(%.1f B/row) need=%.2f B charge=3.00 B -> %s by %.1f MiB (%.0f%% of the charge)\n",
          s.name,
          kind,
          build_bytes / 1048576.0,
          kept / 1048576.0,
          peak / 1048576.0,
          static_cast<double>(peak) / rows,
          static_cast<double>(need) / build_bytes,
          need > charge ? "UNDER" : "over",
          (need > charge ? need - charge : charge - need) / 1048576.0,
          100.0 * (need > charge ? need - charge : charge - need) / charge);
      }
      stats.pop_counters();
    };
    measure("cudf::hash_join", [&] {
      return std::make_unique<cudf::hash_join>(view, cudf::null_equality::EQUAL, stream);
    });
    measure("cudf::distinct_hash_join", [&] {
      return std::make_unique<cudf::distinct_hash_join>(view, cudf::null_equality::EQUAL, 0.5, stream);
    });
    measure("cudf::filtered_join", [&] {
      return std::make_unique<cudf::filtered_join>(view, cudf::null_equality::EQUAL, stream);
    });
  }
  cudf::set_current_device_resource(std::move(previous));
  SUCCEED();
}

// R2-P5: cost the routing record adds to one PARTITION deposit. A: the real sink. B: what the sink
// did before the record (the pushes alone). Interleaved blocks, same batches shape.
TEST_CASE("review r2: per-deposit cost of the routing record", "[review_s6_r2][!benchmark][record_cost]")
{
  constexpr std::size_t partitions = 4;
  constexpr std::size_t blocks     = 10;
  constexpr std::size_t per_block  = 200;
  router_fixture fixture{{partition_mode::hash, partition_placement::unpinned(partitions)}};
  std::vector<std::unique_ptr<routed_operator_data>> outputs;
  for (std::size_t i = 0; i < 2 * blocks * per_block; ++i) {
    std::vector<std::shared_ptr<data_batch>> batches;
    std::vector<std::size_t> destinations;
    for (std::size_t p = 0; p < partitions; ++p) {
      batches.push_back(make_numeric_batch<std::int32_t>(
        *fixture.gpu, {static_cast<std::int32_t>(i)}, cudf::type_id::INT32));
      destinations.push_back(p);
    }
    outputs.push_back(std::make_unique<routed_operator_data>(std::move(batches), std::move(destinations)));
  }
  using clock = std::chrono::steady_clock;
  double with_record = 0;
  double pushes_only = 0;
  std::size_t next   = 0;
  for (std::size_t b = 0; b < blocks; ++b) {
    auto start = clock::now();
    for (std::size_t i = 0; i < per_block; ++i) {
      fixture.router.sink(*outputs[next++], default_stream());
    }
    with_record += std::chrono::duration<double, std::nano>(clock::now() - start).count();
    start = clock::now();
    for (std::size_t i = 0; i < per_block; ++i) {
      auto const& out = *outputs[next++];
      for (std::size_t k = 0; k < out.get_data_batches().size(); ++k) {
        fixture.concat.push_data_batch_partitioned(
          "default", out.get_data_batches()[k], out.destinations()[k]);
      }
    }
    pushes_only += std::chrono::duration<double, std::nano>(clock::now() - start).count();
  }
  auto const n = static_cast<double>(blocks * per_block);
  std::printf("[r2-p5] sink with record: %.0f ns/deposit; pushes alone: %.0f ns/deposit; "
              "record adds %.0f ns per deposit of %zu batches\n",
              with_record / n,
              pushes_only / n,
              (with_record - pushes_only) / n,
              partitions);
  auto start = clock::now();
  for (std::size_t i = 0; i < 100000; ++i) {
    (void)fixture.router.routing();
  }
  std::printf("[r2-p5] routing() copy: %.0f ns/call\n",
              std::chrono::duration<double, std::nano>(clock::now() - start).count() / 100000);
  SUCCEED();
}
