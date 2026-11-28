/*
 * Copyright 2026, Sirius Contributors.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "creator/config.hpp"
#include "creator/task_creator.hpp"
#include "data/data_batch_utils.hpp"
#include "op/dynamic_filter/dynamic_filter_publish_plan.hpp"
#include "op/dynamic_filter/dynamic_filter_publisher.hpp"
#include "op/dynamic_filter/dynamic_filter_stats.hpp"
#include "op/dynamic_filter/sirius_dynamic_filter.hpp"
#include "op/early_probe_activation.hpp"
#include "op/partition/partition_sizing.hpp"
#include "op/partition_placement.hpp"
#include "op/scan/dynamic_filter_merge.hpp"
#include "op/scan/sirius_physical_dynamic_filter.hpp"
#include "op/sirius_physical_concat.hpp"
#include "op/sirius_physical_hash_join.hpp"
#include "op/sirius_physical_partition.hpp"
#include "operator/dynamic_filter_replica_test_utils.hpp"
#include "operator/operator_test_utils.hpp"
#include "operator/partitioned_join_test_utils.hpp"
#include "pipeline/pipeline_build_context.hpp"
#include "pipeline/sirius_pipeline.hpp"
#include "query_id.hpp"
#include "utils/test_physical_operator.hpp"

#include <cudf/column/column_factories.hpp>
#include <cudf/scalar/scalar.hpp>
#include <cudf/table/table.hpp>
#include <cudf/utilities/default_stream.hpp>
#include <cudf/utilities/memory_resource.hpp>

#include <catch.hpp>
#include <cucascade/data/data_repository.hpp>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <latch>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace op = sirius::op;
using op::activation_verdict;
using op::early_probe_activation;
using op::early_probe_mode;
using op::gpu_headroom;
using op::sirius_physical_operator;
using op::TaskCreationHint;
using sirius::test::operator_utils::controllable_pipeline;
using sirius::test::operator_utils::make_partitioned_join;
using sirius::test::operator_utils::partitioned_join;

//===----------------------------------------------------------------------===//
// Hand-built plans
//===----------------------------------------------------------------------===//

/// A filter operator and the Channel it reads, standing for a scan with a dynamic filter.
struct consumer {
  std::shared_ptr<op::sirius_dynamic_filter_set> channel;
  sirius_physical_operator* op = nullptr;
};

/// Owns the operators, pipelines and repositories of one hand-built plan.
struct plan {
  /// A pipeline of `members`, first operator first; not finished.
  std::shared_ptr<controllable_pipeline> pipeline(std::vector<sirius_physical_operator*> members)
  {
    auto result = std::make_shared<controllable_pipeline>(/*finished_at_start=*/false);
    for (auto* member : members) {
      build_state.add_pipeline_operator(*result, *member);
      member->set_pipeline(result);
    }
    pipelines.push_back(result);
    return result;
  }

  /// Feeds `producer`'s output into `port_id` of `target`.
  cucascade::shared_data_repository* connect(
    sirius_physical_operator& target,
    std::string_view port_id,
    std::shared_ptr<sirius::pipeline::sirius_pipeline> producer)
  {
    repositories.push_back(std::make_unique<cucascade::shared_data_repository>());
    auto port           = std::make_unique<sirius_physical_operator::port>();
    port->type          = op::MemoryBarrierType::FULL;
    port->repo          = repositories.back().get();
    port->src_pipeline  = std::move(producer);
    port->dest_pipeline = target.get_pipeline();
    target.add_port(port_id, std::move(port));
    return repositories.back().get();
  }

  /// An operator that reads no Channel.
  sirius_physical_operator& plain()
  {
    owned.push_back(duckdb::make_uniq<op::test_physical_operator>(
      op::SiriusPhysicalOperatorType::PROJECTION, duckdb::vector<sirius::logical_type>{}, 0));
    return *owned.back();
  }

  /// A filter operator reading a new Channel.
  consumer filter()
  {
    consumer result;
    result.channel = std::make_shared<op::sirius_dynamic_filter_set>();
    owned.push_back(duckdb::make_uniq<op::scan::sirius_physical_dynamic_filter>(
      duckdb::vector<sirius::logical_type>{},
      0,
      op::scan::make_dynamic_filter_consumer(
        result.channel,
        op::scan::dynamic_filter_apply_mode::MEMBERSHIP_MASKS_ONLY,
        /*keep_threshold=*/1.0,
        /*decode_bindings=*/{},
        /*stats=*/nullptr)));
    result.op = owned.back().get();
    return result;
  }

  /// A one-operator pipeline reading `source`'s Channel: the scan side of a join input.
  std::shared_ptr<controllable_pipeline> scan(consumer const& source)
  { return pipeline({source.op}); }

  /// A one-operator pipeline reading no Channel.
  std::shared_ptr<controllable_pipeline> scan() { return pipeline({&plain()}); }

  [[nodiscard]] std::vector<std::shared_ptr<sirius::pipeline::sirius_pipeline>> all_pipelines()
    const
  {
    std::vector<std::shared_ptr<sirius::pipeline::sirius_pipeline>> result{pipelines.begin(),
                                                                           pipelines.end()};
    result.insert(result.end(), real_pipelines.begin(), real_pipelines.end());
    return result;
  }

  /// Makes a real `sirius_pipeline` bound to the test's query and task creator.
  std::function<std::shared_ptr<sirius::pipeline::sirius_pipeline>()> make_real_pipeline;
  std::vector<std::shared_ptr<sirius::pipeline::sirius_pipeline>> real_pipelines;

  sirius::pipeline::sirius_pipeline_build_state build_state;
  std::size_t next_operator_id = 0;
  std::vector<std::shared_ptr<controllable_pipeline>> pipelines;
  std::vector<duckdb::unique_ptr<sirius_physical_operator>> owned;
  std::vector<std::unique_ptr<cucascade::shared_data_repository>> repositories;
};

/// A real hash join over PARTITION and CONCAT operators, wired into a `plan`.
struct wired_join {
  partitioned_join tree;
  op::sirius_physical_concat* build_concat = nullptr;
  op::sirius_physical_concat* probe_concat = nullptr;
  /// The build PARTITION's pipeline: a real `sirius_pipeline` that closes through
  /// `update_pipeline_status`.
  std::shared_ptr<sirius::pipeline::sirius_pipeline> build_layout;
  std::shared_ptr<controllable_pipeline> build_source;           ///< Feeds the build PARTITION
  std::shared_ptr<controllable_pipeline> build_delivery;         ///< The build CONCAT's pipeline
  std::shared_ptr<controllable_pipeline> probe_delivery;         ///< The probe CONCAT's pipeline
  std::shared_ptr<controllable_pipeline> output;                 ///< The join's own pipeline
  cucascade::shared_data_repository* pending_build   = nullptr;  ///< The build CONCAT's input
  cucascade::shared_data_repository* deposited_build = nullptr;  ///< The join's build port
  cucascade::shared_data_repository* probe_input     = nullptr;  ///< The join's probe port

  [[nodiscard]] op::sirius_physical_hash_join& join() const { return *tree.join; }

  /// Negotiates BUILD_PROBE for a small build, as the build PARTITION does when it sizes.
  void enter_build_probe()
  {
    auto const strategy = join().get_partition_strategy({.total_bytes          = 100 << 20,
                                                         .is_build_side        = true,
                                                         .build_foldable       = true,
                                                         .combined_total_bytes = 200 << 20,
                                                         .total_rows           = 1000,
                                                         .measured_rows        = 1000,
                                                         .resident_bytes       = 100 << 20});
    REQUIRE(strategy.build_probe);
    join().set_placement(std::make_shared<op::partition_placement const>(strategy.placement));
  }

  /// The producer the join's hint names, or null when it names none.
  [[nodiscard]] sirius_physical_operator* asked_producer()
  {
    auto const hint = join().get_next_task_hint();
    if (!hint) { return nullptr; }
    REQUIRE(hint->hint == TaskCreationHint::WAITING_FOR_INPUT_DATA);
    return hint->producer;
  }

  /// The build PARTITION's last task completing: the real closure. Finalizing the PARTITION leaves
  /// the join's session Terminal under the pipeline's status lock (a finalize listener, standing
  /// for the PARTITION's input observer); then the pipeline posts its Closure Wakes.
  void close_build_layout(bool original_pipeline = true)
  { build_layout->update_pipeline_status(original_pipeline); }
};

/// Wires a join whose build side reads `build_source` and whose probe side reads `probe_source`.
wired_join wire_join(plan& graph,
                     std::shared_ptr<controllable_pipeline> build_source,
                     std::shared_ptr<controllable_pipeline> probe_source,
                     sirius::test::operator_utils::partitioned_join_options options = {},
                     early_probe_mode mode = early_probe_mode::all_joins)
{
  REQUIRE(graph.make_real_pipeline);
  wired_join wired;
  wired.tree               = make_partitioned_join(std::move(options));
  wired.join().early_probe = mode;
  wired.probe_concat       = &wired.join().children[0]->Cast<op::sirius_physical_concat>();
  wired.build_concat       = &wired.join().children[1]->Cast<op::sirius_physical_concat>();

  // Numbered as pipeline conversion would number them.
  for (sirius_physical_operator* member :
       std::initializer_list<sirius_physical_operator*>{&wired.join(),
                                                        wired.build_concat,
                                                        wired.probe_concat,
                                                        wired.tree.build_partition,
                                                        wired.tree.probe_partition}) {
    member->operator_id = graph.next_operator_id++;
  }

  wired.build_layout = graph.make_real_pipeline();
  graph.build_state.add_pipeline_operator(*wired.build_layout, *wired.tree.build_partition);
  wired.tree.build_partition->set_pipeline(wired.build_layout);
  graph.real_pipelines.push_back(wired.build_layout);
  // The build side has no input left, so the first status update closes the layout pipeline.
  build_source->finished = true;
  wired.build_source     = build_source;
  wired.tree.build_partition->add_finalize_listener(
    [join = &wired.join()] { join->dynamic_filter_session().finalize_input(); });
  wired.build_delivery = graph.pipeline({wired.build_concat});
  auto probe_layout    = graph.pipeline({wired.tree.probe_partition});
  wired.probe_delivery = graph.pipeline({wired.probe_concat});
  wired.output         = graph.pipeline({&wired.join()});

  graph.connect(*wired.tree.build_partition, "default", std::move(build_source));
  wired.pending_build   = graph.connect(*wired.build_concat, "default", wired.build_layout);
  wired.deposited_build = graph.connect(wired.join(), "build", wired.build_delivery);
  graph.connect(*wired.tree.probe_partition, "default", std::move(probe_source));
  graph.connect(*wired.probe_concat, "default", std::move(probe_layout));
  wired.probe_input = graph.connect(wired.join(), "default", wired.probe_delivery);
  return wired;
}

/// One GPU with a real memory space, as Memory Admission reads it.
struct gpu_fixture {
  static constexpr std::size_t capacity = std::size_t{512} << 20;
  std::unique_ptr<sirius::memory::sirius_memory_reservation_manager> memory_manager =
    sirius::test::operator_utils::initialize_memory_manager(1, {.gpu_bytes = capacity});
  cucascade::memory::memory_space* space =
    memory_manager->get_memory_space(cucascade::memory::Tier::GPU, 0);
  op::dynamic_filter_stats stats;

  /// The GPU with spilling configured to stop at `stop_threshold_bytes` of usage.
  [[nodiscard]] std::vector<early_probe_activation::admission_space> spaces(
    std::size_t stop_threshold_bytes = std::numeric_limits<std::size_t>::max()) const
  {
    return {
      {.space = space, .capacity_bytes = capacity, .stop_threshold_bytes = stop_threshold_bytes}};
  }

  /// The GPU's usage as Memory Admission measures it.
  [[nodiscard]] std::size_t used() const { return capacity - space->get_available_memory(); }

  /// A one-column batch of `rows` INT64 values resident on the GPU.
  [[nodiscard]] std::shared_ptr<cucascade::data_batch> batch(cudf::size_type rows) const
  {
    auto stream = space->acquire_stream();
    std::vector<std::unique_ptr<cudf::column>> columns;
    columns.push_back(cudf::make_numeric_column(cudf::data_type{cudf::type_id::INT64},
                                                rows,
                                                cudf::mask_state::UNALLOCATED,
                                                stream,
                                                space->get_default_allocator()));
    auto result = sirius::make_data_batch(
      cudf::table{std::move(columns)}, *space, stream, sirius::telemetry::batch_telemetry_info{});
    stream.sync();
    return result;
  }
};

/// A one-key Publication Plan that publishes into `channel`.
op::dynamic_filter_publish_plan plan_publishing_to(
  gpu_fixture& gpu, std::shared_ptr<op::sirius_dynamic_filter_set> channel)
{
  std::vector<op::dynamic_filter_publish_plan::probe_target> targets;
  targets.push_back(
    {.filter_set               = std::move(channel),
     .route_class              = op::dynamic_filter_route_class::scan,
     .accepts_zone_map_filters = true,
     .key_bindings             = {{.admitted_key_index   = 0,
                                   .channel_push_ordinal = 0,
                                   .probe_storage_type   = cudf::data_type{cudf::type_id::INT32}}}});
  return op::dynamic_filter_publish_plan{
    {{.planner_condition_index = 0,
      .build_key_ordinal       = 0,
      .storage_type            = cudf::data_type{cudf::type_id::INT32},
      .key_shape               = {},
      .build_key_domain        = {},
      .build_key_proven_unique = false}},
    std::move(targets),
    sirius::test::replica::get_replica_spaces(*gpu.memory_manager, 1)};
}

//===----------------------------------------------------------------------===//
// Review fixtures: a task creator that answers requests, and the query it serves
//===----------------------------------------------------------------------===//

using sirius::creator::task_creator;
using sirius::creator::task_creator_config;
using sirius::pipeline::sirius_pipeline;

/// Models the task creator's manager at its fastest: every posted request is answered by one
/// `get_next_task_hint()` on the requested operator before `schedule` returns. A wake posted
/// before its condition is visible would therefore be answered too early, and lost.
class hinting_creator final : public task_creator {
 public:
  using task_creator::task_creator;

  void schedule(sirius_physical_operator* request) override
  {
    if (throw_non_std) { throw 42; }
    if (conditions && !conditions()) { posted_before_visible.fetch_add(1); }
    posted.fetch_add(1);
    if (before_hint) { before_hint(); }
    auto const forbidden = must_not_activate && must_not_activate();
    auto const hint      = request->get_next_task_hint();
    if (hint && hint->producer == probe_head) {
      named_probe.fetch_add(1);
      if (forbidden) { activated_after_close.fetch_add(1); }
    }
  }

  void reset(sirius_physical_operator* head)
  {
    probe_head            = head;
    posted                = 0;
    named_probe           = 0;
    posted_before_visible = 0;
    activated_after_close = 0;
    conditions            = {};
    before_hint           = {};
    must_not_activate     = {};
  }

  sirius_physical_operator* probe_head = nullptr;
  std::function<bool()> conditions;         ///< Every activation condition is visible
  std::function<void()> before_hint;        ///< Runs between the post and its answer
  std::function<bool()> must_not_activate;  ///< The join was closed before this request's answer
  bool throw_non_std = false;
  std::atomic<int> posted{0};
  std::atomic<int> named_probe{0};
  std::atomic<int> posted_before_visible{0};
  std::atomic<int> activated_after_close{0};
};

/// One query's lifecycle registration, task creator and GPU.
template <typename Creator>
struct engine {
  engine() : creator(lifecycle, task_creator_config{}, *gpu.memory_manager)
  { lifecycle.open_query(query_id); }

  /// Makes `graph` build its build-layout pipelines as real pipelines of this query.
  void adopt(plan& graph)
  {
    graph.make_real_pipeline = [this] {
      auto result = std::make_shared<sirius_pipeline>(build_ctx);
      result->set_query_id(query_id);
      result->set_priority(3);
      result->set_task_creator(&creator);
      return result;
    };
  }

  gpu_fixture gpu;
  sirius::query_id_t query_id = sirius::make_query_id(77);
  sirius::pipeline::pipeline_build_context build_ctx{nullptr};
  sirius::exec::query_lifecycle_registry lifecycle;
  Creator creator;
};

/// Starts `count` threads that all leave a spin gate at once.
class racers {
 public:
  explicit racers(std::ptrdiff_t count) : _ready(count) {}

  template <typename Body>
  void add(Body body)
  {
    _threads.emplace_back([this, body = std::move(body)]() mutable {
      _ready.count_down();
      while (!_go.load(std::memory_order_acquire)) {}
      body();
    });
  }

  void run()
  {
    _ready.wait();
    _go.store(true, std::memory_order_release);
    for (auto& thread : _threads) {
      thread.join();
    }
  }

 private:
  std::latch _ready;
  std::atomic<bool> _go{false};
  std::vector<std::thread> _threads;
};

std::shared_ptr<op::sirius_dynamic_filter const> zone_filter()
{
  auto const scalar = [](std::int32_t value) -> std::unique_ptr<cudf::scalar> {
    return std::make_unique<cudf::numeric_scalar<std::int32_t>>(
      value, true, cudf::get_default_stream(), cudf::get_current_device_resource_ref());
  };
  std::vector<op::zone_map_entry> zones;
  zones.push_back(op::zone_map_entry{scalar(1), scalar(9)});
  return std::make_shared<op::sirius_dynamic_zone_map_filter const>(std::move(zones));
}

}  // namespace

//===----------------------------------------------------------------------===//
// T12: the closure of the build-layout pipeline racing an ordinary request
//===----------------------------------------------------------------------===//

TEST_CASE(
  "review S6 T12: a pipeline closure racing an ordinary request activates the join exactly "
  "once and loses no wake",
  "[review_s6][review_s6_t12]")
{
  engine<hinting_creator> eng;
  constexpr int iterations = 3000;
  // Who named the probe producer, per way the ordinary request was timed.
  std::array<int, 3> ordinary_won{};
  std::array<int, 3> wake_won{};
  int failures = 0;

  for (int iteration = 0; iteration < iterations; ++iteration) {
    op::dynamic_filter_stats stats;
    plan graph;
    eng.adopt(graph);
    auto wired = wire_join(graph, graph.scan(), graph.scan());
    op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
    REQUIRE(wired.join().early_probe_state().armed());
    wired.enter_build_probe();
    REQUIRE(wired.asked_producer() == wired.build_concat);

    auto& creator = eng.creator;
    creator.reset(wired.probe_concat);
    creator.conditions = [&] {
      return wired.build_layout->is_pipeline_finished() &&
             wired.join().dynamic_filter_session().terminal();
    };

    auto const timing                        = iteration % 3;
    sirius_physical_operator* ordinary_named = nullptr;
    racers race{2};
    race.add([&] { wired.close_build_layout(iteration % 2 == 0); });
    race.add([&] {
      // 0: at once. 1: between the closure becoming visible and its wake. 2: with or after the
      // wake.
      if (timing == 1) {
        while (!wired.build_layout->is_pipeline_finished()) {}
      } else if (timing == 2) {
        while (creator.posted.load() == 0) {}
      }
      auto const hint = wired.join().get_next_task_hint();
      ordinary_named  = hint ? hint->producer : nullptr;
    });
    race.run();

    auto const ordinary_activated = ordinary_named == wired.probe_concat;
    auto const activations        = creator.named_probe.load() + (ordinary_activated ? 1 : 0);
    (ordinary_activated ? ordinary_won : wake_won)[timing] += 1;
    auto const ok = creator.posted.load() == 1 && creator.posted_before_visible.load() == 0 &&
                    activations == 1 && wired.join().early_probe_state().activated() &&
                    (ordinary_activated || ordinary_named == wired.build_concat) &&
                    stats.early_probe_activations.load() == 1 &&
                    stats.early_probe_activations_closed.load() == 0;
    if (!ok) {
      ++failures;
      UNSCOPED_INFO("iteration " << iteration << " timing " << timing << " posted "
                                 << creator.posted.load() << " posted_before_visible "
                                 << creator.posted_before_visible.load() << " activations "
                                 << activations << " activated "
                                 << wired.join().early_probe_state().activated() << " verdict "
                                 << to_string(wired.join().early_probe_state().last_verdict()));
    }
    // Every later request names the build producer again.
    if (wired.asked_producer() != wired.build_concat) { ++failures; }
  }

  CHECK(failures == 0);
  WARN("T12 interleavings (ordinary request won / closure wake won) at once: "
       << ordinary_won[0] << "/" << wake_won[0] << ", between visible and wake: " << ordinary_won[1]
       << "/" << wake_won[1] << ", with the wake: " << ordinary_won[2] << "/" << wake_won[2]);
  // Both orders were exercised.
  CHECK(ordinary_won[0] + ordinary_won[1] + ordinary_won[2] > 0);
  CHECK(wake_won[0] + wake_won[1] + wake_won[2] > 0);
}

TEST_CASE(
  "review S6 T12: a join that finalizes while its build-layout pipeline closes is never "
  "activated afterwards",
  "[review_s6][review_s6_t12]")
{
  // Reachable with a LIMIT above the join: its pipeline finishes while the build side still runs.
  engine<hinting_creator> eng;
  constexpr int iterations = 2000;
  int activated_first      = 0;
  int closed_first         = 0;
  int wake_skipped         = 0;
  int failures             = 0;

  for (int iteration = 0; iteration < iterations; ++iteration) {
    op::dynamic_filter_stats stats;
    plan graph;
    eng.adopt(graph);
    auto wired = wire_join(graph, graph.scan(), graph.scan());
    op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
    wired.enter_build_probe();
    REQUIRE(wired.asked_producer() == wired.build_concat);

    auto& creator = eng.creator;
    creator.reset(wired.probe_concat);
    std::atomic<bool> finalize_returned{false};
    creator.must_not_activate = [&] { return finalize_returned.load(); };

    racers race{2};
    race.add([&] { wired.close_build_layout(iteration % 2 == 0); });
    race.add([&] {
      if (iteration % 3 == 1) {
        while (!wired.build_layout->is_pipeline_finished()) {}
      }
      wired.join().finalize_operator();
      finalize_returned.store(true);
    });
    race.run();

    auto const activations = stats.early_probe_activations.load();
    auto const closed      = stats.early_probe_activations_closed.load();
    activated_first += static_cast<int>(activations);
    closed_first += static_cast<int>(closed);
    wake_skipped += creator.posted.load() == 0 ? 1 : 0;
    auto ok = activations + closed == 1 &&
              static_cast<std::uint64_t>(creator.named_probe.load()) == activations &&
              creator.activated_after_close.load() == 0 &&
              !wired.join().early_probe_state().armed();
    // No request after the finalization names the probe producer through an activation.
    for (int repeat = 0; repeat < 3; ++repeat) {
      auto const hint = wired.join().get_next_task_hint();
      ok              = ok && stats.early_probe_activations.load() == activations;
      (void)hint;
    }
    if (!ok) {
      ++failures;
      UNSCOPED_INFO("iteration " << iteration << " activations " << activations << " closed "
                                 << closed << " named " << creator.named_probe.load()
                                 << " after_close " << creator.activated_after_close.load());
    }
  }
  CHECK(failures == 0);
  WARN("finalize race: activated first " << activated_first << ", closed first " << closed_first
                                         << ", wake skipped (target finalized) " << wake_skipped);
}

//===----------------------------------------------------------------------===//
// Many concurrent requests while the conditions arrive
//===----------------------------------------------------------------------===//

TEST_CASE(
  "review S6: many concurrent requests while the session, a Channel and the layout become "
  "final name the probe producer exactly once",
  "[review_s6][review_s6_many]")
{
  engine<hinting_creator> eng;
  constexpr int iterations = 400;
  constexpr int askers     = 6;
  int failures             = 0;
  int by_wake              = 0;

  for (int iteration = 0; iteration < iterations; ++iteration) {
    op::dynamic_filter_stats stats;
    plan graph;
    eng.adopt(graph);
    auto const probe_scan = graph.filter();
    // `other` publishes into the scan this join's probe side starts.
    auto other      = wire_join(graph,
                                graph.scan(),
                                graph.scan(),
                                {.filter_plan = plan_publishing_to(eng.gpu, probe_scan.channel)},
                                early_probe_mode::off);
    auto probe_side = graph.scan(probe_scan);
    auto wired      = wire_join(graph, graph.scan(), probe_side);
    other.join().seal_dynamic_filter_plan();
    op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
    wired.enter_build_probe();
    REQUIRE(wired.join().early_probe_state().armed());
    REQUIRE(wired.asked_producer() == wired.build_concat);

    auto& creator = eng.creator;
    creator.reset(wired.probe_concat);
    creator.conditions = [&] {
      // Each wake must find the closure that posted it; the last one finds everything.
      return wired.build_layout->is_pipeline_finished() ||
             other.build_layout->is_pipeline_finished();
    };
    std::atomic<bool> stop{false};
    std::atomic<int> named{0};
    std::atomic<int> other_producers{0};
    racers race{askers + 1};
    for (int asker = 0; asker < askers; ++asker) {
      race.add([&] {
        auto const ask = [&] {
          auto const hint = wired.join().get_next_task_hint();
          if (hint && hint->producer == wired.probe_concat) {
            named.fetch_add(1);
          } else if (!hint || hint->producer != wired.build_concat) {
            other_producers.fetch_add(1);
          }
        };
        while (!stop.load(std::memory_order_acquire)) {
          ask();
        }
        ask();
      });
    }
    race.add([&] {
      if (iteration % 2 == 0) {
        wired.close_build_layout();
        other.close_build_layout();
      } else {
        other.close_build_layout();
        wired.close_build_layout();
      }
      stop.store(true, std::memory_order_release);
    });
    race.run();

    // Both closures target `wired`: its own layout, and `other`'s Construction Site.
    auto const total = named.load() + creator.named_probe.load();
    by_wake += creator.named_probe.load();
    auto const ok = total == 1 && other_producers.load() == 0 &&
                    creator.posted_before_visible.load() == 0 &&
                    wired.join().early_probe_state().activated() &&
                    wired.join().early_probe_state().last_verdict() == activation_verdict::open;
    if (!ok) {
      ++failures;
      UNSCOPED_INFO("iteration " << iteration << " named " << named.load() << " by wake "
                                 << creator.named_probe.load() << " other "
                                 << other_producers.load() << " posted " << creator.posted.load()
                                 << " verdict "
                                 << to_string(wired.join().early_probe_state().last_verdict()));
    }
  }
  CHECK(failures == 0);
  WARN("many-askers: activations claimed by a closure wake " << by_wake << " of " << iterations);
}

//===----------------------------------------------------------------------===//
// The lock-free terminal flags
//===----------------------------------------------------------------------===//

TEST_CASE(
  "review S6: a reader that sees a Channel terminal sees every filter, and never sees it "
  "open again",
  "[review_s6][review_s6_terminal]")
{
  using completion         = op::sirius_dynamic_filter_set::completion;
  constexpr int iterations = 3000;
  constexpr int producers  = 3;
  constexpr int readers    = 2;
  auto const filter        = zone_filter();
  std::atomic<int> missing_filters{0};
  std::atomic<int> snapshot_disagreed{0};
  std::atomic<int> reopened{0};

  for (int iteration = 0; iteration < iterations; ++iteration) {
    op::sirius_dynamic_filter_set channel;
    std::vector<op::sirius_dynamic_filter_set::producer> handles;
    for (int index = 0; index < producers; ++index) {
      handles.push_back(channel.register_producer({static_cast<std::size_t>(index)}));
    }
    racers race{producers + 1 + readers};
    for (int index = 0; index < producers; ++index) {
      race.add([&, index] {
        (void)handles[index].push_filter(static_cast<std::size_t>(index), filter);
        handles[index].finish(completion::PUBLISHED);
      });
    }
    race.add([&] { channel.freeze_registration(); });
    for (int reader = 0; reader < readers; ++reader) {
      race.add([&, reader] {
        while (true) {
          if (reader == 1) {
            // A locked snapshot that reports terminal obliges the flag.
            auto const snapshot = channel.snapshot();
            if (snapshot.terminal() && !channel.terminal()) { snapshot_disagreed.fetch_add(1); }
          }
          if (channel.terminal()) { break; }
        }
        auto const snapshot = channel.snapshot();
        if (!snapshot.terminal()) { snapshot_disagreed.fetch_add(1); }
        if (snapshot.entries().size() != producers) { missing_filters.fetch_add(1); }
        for (int repeat = 0; repeat < 64; ++repeat) {
          if (!channel.terminal()) { reopened.fetch_add(1); }
        }
      });
    }
    race.run();
  }
  CHECK(missing_filters.load() == 0);
  CHECK(snapshot_disagreed.load() == 0);
  CHECK(reopened.load() == 0);
}

TEST_CASE("review S6: a Channel is not terminal while a producer or the freeze is outstanding",
          "[review_s6][review_s6_terminal]")
{
  using completion         = op::sirius_dynamic_filter_set::completion;
  constexpr int iterations = 3000;
  std::atomic<int> early{0};
  for (int iteration = 0; iteration < iterations; ++iteration) {
    op::sirius_dynamic_filter_set channel;
    auto first  = channel.register_producer({0});
    auto second = channel.register_producer({1});
    // The writers stop one step short of terminal; which step is left alternates.
    auto const leave_unfrozen = iteration % 2 == 0;
    std::atomic<bool> done{false};
    racers race{3};
    race.add([&] { first.finish(completion::PUBLISHED); });
    race.add([&] {
      if (leave_unfrozen) {
        second.finish(completion::SKIPPED);
      } else {
        channel.freeze_registration();
      }
      done.store(true);
    });
    race.add([&] {
      while (!done.load()) {
        if (channel.terminal() || channel.snapshot().terminal()) { early.fetch_add(1); }
      }
      if (channel.terminal() || channel.snapshot().terminal()) { early.fetch_add(1); }
    });
    race.run();
    // The last step makes it terminal.
    if (leave_unfrozen) {
      channel.freeze_registration();
    } else {
      second.finish(completion::FAILED);
    }
    if (!channel.terminal()) { early.fetch_add(1); }
  }
  CHECK(early.load() == 0);
}

TEST_CASE("review S6: a reader that sees a session terminal sees its Channel terminal",
          "[review_s6][review_s6_terminal]")
{
  gpu_fixture gpu;
  constexpr int iterations = 2000;
  std::atomic<int> channel_behind{0};
  std::atomic<int> reopened{0};
  std::atomic<int> early{0};
  for (int iteration = 0; iteration < iterations; ++iteration) {
    auto channel = std::make_shared<op::sirius_dynamic_filter_set>();
    op::dynamic_filter_publication_session session{plan_publishing_to(gpu, channel), &gpu.stats};
    if (session.terminal()) { early.fetch_add(1); }
    std::atomic<bool> writers_started{false};
    racers race{4};
    // finalize_input seals (freezes the Channel) and completes; a racing cancel completes only.
    race.add([&] {
      writers_started.store(true);
      session.finalize_input();
    });
    race.add([&] {
      writers_started.store(true);
      if (iteration % 2 == 0) { session.finalize_input(); }
    });
    for (int reader = 0; reader < 2; ++reader) {
      race.add([&] {
        while (true) {
          auto const started = writers_started.load();
          if (session.terminal()) {
            if (!started) { early.fetch_add(1); }
            break;
          }
        }
        // What `early_probe_activation::claim` and a consumer read next.
        if (!channel->terminal()) { channel_behind.fetch_add(1); }
        if (!channel->snapshot().terminal()) { channel_behind.fetch_add(1); }
        for (int repeat = 0; repeat < 64; ++repeat) {
          if (!session.terminal()) { reopened.fetch_add(1); }
        }
      });
    }
    race.run();
  }
  CHECK(channel_behind.load() == 0);
  CHECK(reopened.load() == 0);
  CHECK(early.load() == 0);
}

//===----------------------------------------------------------------------===//
// Teardown
//===----------------------------------------------------------------------===//

TEST_CASE("review S6: a Closure Wake racing the retirement of its query leaves no work behind",
          "[review_s6][review_s6_teardown]")
{
  engine<task_creator> eng;
  constexpr int iterations = 2000;
  int queued               = 0;
  int failures             = 0;
  for (int iteration = 0; iteration < iterations; ++iteration) {
    eng.query_id = sirius::make_query_id(1000 + static_cast<std::uint64_t>(iteration));
    eng.lifecycle.open_query(eng.query_id);
    op::dynamic_filter_stats stats;
    {
      plan graph;
      eng.adopt(graph);
      auto wired = wire_join(graph, graph.scan(), graph.scan());
      // schedule() reads the target's query and priority from its pipeline.
      wired.output->set_query_id(eng.query_id);
      wired.output->set_priority(3);
      op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
      wired.enter_build_probe();

      racers race{2};
      race.add([&] { wired.close_build_layout(iteration % 2 == 0); });
      race.add([&] {
        if (iteration % 3 == 1) {
          while (!wired.build_layout->is_pipeline_finished()) {}
        }
        // As SiriusContext::retire_query_work: stop admitting, then drain what was queued.
        eng.lifecycle.quiesce_and_wait_for_submissions(eng.query_id);
        eng.creator.discard_pending_tasks(eng.query_id);
      });
      race.run();
      queued += static_cast<int>(eng.lifecycle.activity(eng.query_id).work);
      // A request admitted before the quiesce was drained by it, or is drained now; none survives
      // to dereference the plan destroyed at the end of this scope.
      eng.creator.discard_pending_tasks(eng.query_id);
      if (eng.lifecycle.activity(eng.query_id).work != 0 ||
          eng.lifecycle.activity(eng.query_id).submissions != 0 ||
          !wired.build_layout->is_pipeline_finished()) {
        ++failures;
      }
    }
    eng.lifecycle.close(eng.query_id);
  }
  CHECK(failures == 0);
  // A request that outlives the retiring thread's drain would dereference a destroyed plan.
  CHECK(queued == 0);
}

TEST_CASE(
  "review S6: a target that finalizes between the wake's check and its answer is not "
  "activated",
  "[review_s6][review_s6_teardown]")
{
  engine<hinting_creator> eng;
  op::dynamic_filter_stats stats;
  plan graph;
  eng.adopt(graph);
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
  wired.enter_build_probe();
  eng.creator.reset(wired.probe_concat);
  // post_closure_wakes saw `finalized == false`; the join finalizes before the request is served.
  eng.creator.before_hint       = [&] { wired.join().finalize_operator(); };
  eng.creator.must_not_activate = [] { return true; };

  REQUIRE_NOTHROW(wired.close_build_layout());

  CHECK(eng.creator.posted.load() == 1);
  CHECK(eng.creator.named_probe.load() == 0);
  CHECK(eng.creator.activated_after_close.load() == 0);
  CHECK_FALSE(wired.join().early_probe_state().activated());
  CHECK(stats.early_probe_activations.load() == 0);
  CHECK(stats.early_probe_activations_closed.load() == 1);
}

//===----------------------------------------------------------------------===//
// post_closure_wakes failure modes
//===----------------------------------------------------------------------===//

TEST_CASE(
  "review S6: a pipeline without a task creator closes and the next ordinary request "
  "activates",
  "[review_s6][review_s6_post]")
{
  engine<hinting_creator> eng;
  op::dynamic_filter_stats stats;
  plan graph;
  eng.adopt(graph);
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  wired.build_layout->set_task_creator(nullptr);
  op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
  wired.enter_build_probe();
  eng.creator.reset(wired.probe_concat);

  REQUIRE_NOTHROW(wired.close_build_layout());

  CHECK(wired.build_layout->is_pipeline_finished());
  CHECK(eng.creator.posted.load() == 0);
  CHECK(wired.join().early_probe_state().armed());
  CHECK(wired.asked_producer() == wired.probe_concat);
}

TEST_CASE(
  "review S6: a non-std exception from schedule escapes the closure after the pipeline is "
  "marked finished",
  "[review_s6][review_s6_post]")
{
  // Characterization, not a contract: post_closure_wakes catches std::exception only (as
  // notify_downstream_pipelines does).
  engine<hinting_creator> eng;
  op::dynamic_filter_stats stats;
  plan graph;
  eng.adopt(graph);
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  op::wire_early_probe_activation(graph.all_pipelines(), eng.gpu.spaces(), &stats);
  wired.enter_build_probe();
  eng.creator.reset(wired.probe_concat);
  eng.creator.throw_non_std = true;

  auto escaped = false;
  try {
    wired.close_build_layout();
  } catch (int) {
    escaped = true;
  }
  WARN("non-std exception from schedule escaped update_pipeline_status: " << escaped);
  CHECK(wired.build_layout->is_pipeline_finished());
  // The transition is spent: a second status update posts no wake.
  eng.creator.throw_non_std = false;
  wired.close_build_layout(false);
  CHECK(eng.creator.posted.load() == 0);
  // The join is still armed and the next ordinary request activates it.
  CHECK(wired.join().early_probe_state().armed());
  CHECK(wired.asked_producer() == wired.probe_concat);
}

// Positive control for the leak-enabled ASan run: hidden, and expected to be reported by LSan.
TEST_CASE("review S6 control: a deliberate leak is reported by LeakSanitizer",
          "[.][review_s6_leak_control]")
{
  struct node {
    std::shared_ptr<node> next;
    std::array<char, 4096> payload{};
  };
  auto first   = std::make_shared<node>();
  auto second  = std::make_shared<node>();
  first->next  = second;
  second->next = first;  // A shared_ptr cycle, the shape the review looked for.
  SUCCEED();
}
