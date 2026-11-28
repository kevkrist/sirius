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

/**
 * @file test_early_probe_activation.cpp
 * @brief Early Probe Activation: the pure decisions, the Started Consumers walk over hand-built
 * plans, and the hint sequence of a real hash join with its PARTITION and CONCAT operators.
 *
 * The plans are wired by hand: every operator is the only member of its pipeline unless a test says
 * otherwise, and a test finishes a pipeline by setting a flag. No task runs.
 */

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
#include "pipeline/sirius_pipeline.hpp"
#include "utils/test_physical_operator.hpp"

#include <cudf/column/column_factories.hpp>
#include <cudf/table/table.hpp>

#include <catch.hpp>
#include <cucascade/data/data_repository.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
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
  cucascade::shared_data_repository* connect(sirius_physical_operator& target,
                                             std::string_view port_id,
                                             std::shared_ptr<controllable_pipeline> producer)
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
  {
    return pipeline({source.op});
  }

  /// A one-operator pipeline reading no Channel.
  std::shared_ptr<controllable_pipeline> scan() { return pipeline({&plain()}); }

  [[nodiscard]] std::vector<std::shared_ptr<sirius::pipeline::sirius_pipeline>> all_pipelines()
    const
  {
    return {pipelines.begin(), pipelines.end()};
  }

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
  std::shared_ptr<controllable_pipeline> build_layout;           ///< The build PARTITION's pipeline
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

  /// What the build PARTITION's last task leaves behind: the pipeline finished and, as its
  /// finalizer does, the join's session Terminal.
  void complete_build_layout()
  {
    join().dynamic_filter_session().finalize_input();
    build_layout->finished = true;
  }
};

/// Wires a join whose build side reads `build_source` and whose probe side reads `probe_source`.
wired_join wire_join(plan& graph,
                     std::shared_ptr<controllable_pipeline> build_source,
                     std::shared_ptr<controllable_pipeline> probe_source,
                     sirius::test::operator_utils::partitioned_join_options options = {},
                     early_probe_mode mode = early_probe_mode::all_joins)
{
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

  wired.build_layout   = graph.pipeline({wired.tree.build_partition});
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

[[nodiscard]] std::vector<op::sirius_dynamic_filter_set const*> channels_of(
  std::optional<std::vector<op::started_consumer>> const& started)
{
  REQUIRE(started.has_value());
  std::vector<op::sirius_dynamic_filter_set const*> result;
  for (auto const& entry : *started) {
    result.push_back(entry.channel.get());
  }
  std::ranges::sort(result);
  return result;
}

[[nodiscard]] std::vector<op::sirius_dynamic_filter_set const*> sorted(
  std::vector<op::sirius_dynamic_filter_set const*> channels)
{
  std::ranges::sort(channels);
  return channels;
}

}  // namespace

//===----------------------------------------------------------------------===//
// Pure decisions
//===----------------------------------------------------------------------===//

TEST_CASE("decide_activation opens only when every condition holds", "[early_probe][unit]")
{
  // Every combination of the five facts; the verdict is the first failing one in a fixed order.
  for (unsigned bits = 0; bits < 32; ++bits) {
    op::activation_inputs const inputs{.eligible              = (bits & 1U) != 0,
                                       .build_layout_complete = (bits & 2U) != 0,
                                       .session_terminal      = (bits & 4U) != 0,
                                       .pending_channels      = (bits & 8U) != 0 ? 0U : 3U,
                                       .memory_admitted       = (bits & 16U) != 0};
    auto const expected = !inputs.eligible                ? activation_verdict::ineligible
                          : !inputs.build_layout_complete ? activation_verdict::build_layout_pending
                          : !inputs.session_terminal      ? activation_verdict::session_pending
                          : inputs.pending_channels != 0  ? activation_verdict::channels_pending
                          : !inputs.memory_admitted       ? activation_verdict::memory_refused
                                                          : activation_verdict::open;
    CAPTURE(bits);
    CHECK(op::decide_activation(inputs) == expected);
    CHECK((op::decide_activation(inputs) == activation_verdict::open) == (bits == 31));
  }
  STATIC_REQUIRE(op::decide_activation({}) == activation_verdict::ineligible);
}

TEST_CASE("admits_build_progress keeps every GPU at or below its spill-stop threshold",
          "[early_probe][unit]")
{
  std::array const two_gpus{gpu_headroom{.used_bytes = 10, .stop_threshold_bytes = 60},
                            gpu_headroom{.used_bytes = 40, .stop_threshold_bytes = 60}};

  SECTION("usage plus demand equal to the threshold is admitted")
  {
    CHECK(op::admits_build_progress(two_gpus, std::array<std::size_t, 2>{50, 20}));
  }
  SECTION("one GPU over its threshold refuses the join")
  {
    CHECK_FALSE(op::admits_build_progress(two_gpus, std::array<std::size_t, 2>{50, 21}));
    CHECK_FALSE(op::admits_build_progress(two_gpus, std::array<std::size_t, 2>{51, 0}));
  }
  SECTION("no demand is admitted while usage is at or below the threshold")
  {
    CHECK(op::admits_build_progress(two_gpus, std::array<std::size_t, 2>{0, 0}));
    CHECK(op::admits_build_progress(two_gpus, std::span<std::size_t const>{}));
    std::array const at_threshold{gpu_headroom{.used_bytes = 60, .stop_threshold_bytes = 60}};
    CHECK(op::admits_build_progress(at_threshold, std::array<std::size_t, 1>{0}));
  }
  SECTION("a GPU already above its threshold refuses even without demand")
  {
    std::array const above{gpu_headroom{.used_bytes = 61, .stop_threshold_bytes = 60}};
    CHECK_FALSE(op::admits_build_progress(above, std::array<std::size_t, 1>{0}));
  }
  SECTION("a demand close to the largest size does not wrap around")
  {
    auto const huge = std::numeric_limits<std::size_t>::max();
    CHECK_FALSE(op::admits_build_progress(two_gpus, std::array<std::size_t, 2>{huge, huge}));
    std::array const unbounded{gpu_headroom{.used_bytes = 1, .stop_threshold_bytes = huge}};
    CHECK(op::admits_build_progress(unbounded, std::array<std::size_t, 1>{huge - 1}));
    CHECK_FALSE(op::admits_build_progress(unbounded, std::array<std::size_t, 1>{huge}));
  }
  SECTION("a demand without a GPU to hold it is refused")
  {
    CHECK_FALSE(op::admits_build_progress(two_gpus, std::array<std::size_t, 3>{0, 0, 0}));
    CHECK_FALSE(
      op::admits_build_progress(std::span<gpu_headroom const>{}, std::array<std::size_t, 1>{0}));
  }
  STATIC_REQUIRE(
    op::admits_build_progress(std::array{gpu_headroom{.used_bytes = 1, .stop_threshold_bytes = 4}},
                              std::array<std::size_t, 1>{3}));
}

TEST_CASE("charge_build_batch charges a batch to the GPU that will build it", "[early_probe][unit]")
{
  std::array const gpus{0, 1, 2};
  std::array<std::size_t, 3> demand{};

  SECTION("a batch already on its GPU needs only its working copies there")
  {
    op::charge_build_batch(demand, gpus, 1, 1, 100, op::pending_build_copies);
    CHECK(demand == std::array<std::size_t, 3>{0, 200, 0});
  }
  SECTION("a batch on another GPU, or on none, also has to land")
  {
    op::charge_build_batch(demand, gpus, 1, 2, 100, op::pending_build_copies);
    op::charge_build_batch(demand, gpus, 0, std::nullopt, 10, op::deposited_build_copies);
    CHECK(demand == std::array<std::size_t, 3>{20, 300, 0});
  }
  SECTION("an unpinned batch is charged to every GPU")
  {
    op::charge_build_batch(demand, gpus, std::nullopt, 2, 100, op::pending_build_copies);
    CHECK(demand == std::array<std::size_t, 3>{300, 300, 200});
  }
  SECTION("a batch placed on a GPU the query does not use is charged to every GPU")
  {
    op::charge_build_batch(demand, gpus, 7, std::nullopt, 1, op::deposited_build_copies);
    CHECK(demand == std::array<std::size_t, 3>{2, 2, 2});
  }
  SECTION("sums saturate")
  {
    auto const huge = std::numeric_limits<std::size_t>::max();
    op::charge_build_batch(demand, gpus, 0, 0, huge, op::pending_build_copies);
    op::charge_build_batch(demand, gpus, 0, 0, 5, op::pending_build_copies);
    CHECK(demand == std::array<std::size_t, 3>{huge, 0, 0});
  }
}

TEST_CASE("early_probe_mode spellings round-trip", "[early_probe][unit]")
{
  for (auto const mode :
       {early_probe_mode::off, early_probe_mode::filter_joins, early_probe_mode::all_joins}) {
    CHECK(op::parse_early_probe_mode(op::to_string(mode)) == mode);
  }
  CHECK_FALSE(op::parse_early_probe_mode("on").has_value());
  CHECK_FALSE(op::parse_early_probe_mode("").has_value());
}

//===----------------------------------------------------------------------===//
// Started Consumers
//===----------------------------------------------------------------------===//

TEST_CASE("started_consumers lists the Consumers a probe side starts", "[early_probe][unit]")
{
  plan graph;

  SECTION("a linear probe side yields its scan's Channel once")
  {
    auto const scan = graph.filter();
    // The same Consumer is reachable through two operators of one pipeline and through two ports.
    auto& head       = graph.plain();
    auto scan_side   = graph.pipeline({scan.op, &graph.plain()});
    auto probe_layer = graph.pipeline({&head});
    graph.connect(head, "left", scan_side);
    graph.connect(head, "right", scan_side);
    CHECK(channels_of(op::started_consumers(head)) == sorted({scan.channel.get()}));
    auto const started = op::started_consumers(head);
    REQUIRE(started->size() == 1);
    CHECK(started->front().pipeline == scan_side);
  }

  SECTION("a build-first lower join contributes its build side only")
  {
    auto const build_scan  = graph.filter();
    auto const probe_scan  = graph.filter();
    auto const after_lower = graph.filter();
    auto lower             = wire_join(graph, graph.scan(build_scan), graph.scan(probe_scan));
    // A filter operator that follows the lower join in its pipeline runs only once it probes.
    graph.build_state.add_pipeline_operator(*lower.output, *after_lower.op);
    after_lower.op->set_pipeline(lower.output);
    auto& head = graph.plain();
    graph.pipeline({&head});
    graph.connect(head, "default", lower.output);

    CHECK(channels_of(op::started_consumers(head)) == sorted({build_scan.channel.get()}));
  }

  SECTION("a probe-driven lower join contributes both sides and its own pipeline")
  {
    auto const build_scan  = graph.filter();
    auto const probe_scan  = graph.filter();
    auto const after_lower = graph.filter();
    auto lower             = wire_join(graph,
                           graph.scan(build_scan),
                           graph.scan(probe_scan),
                                       {.join_type = duckdb::JoinType::RIGHT});
    REQUIRE_FALSE(lower.join().build_first());
    graph.build_state.add_pipeline_operator(*lower.output, *after_lower.op);
    after_lower.op->set_pipeline(lower.output);
    auto& head = graph.plain();
    graph.pipeline({&head});
    graph.connect(head, "default", lower.output);

    CHECK(channels_of(op::started_consumers(head)) ==
          sorted({build_scan.channel.get(), probe_scan.channel.get(), after_lower.channel.get()}));
  }

  SECTION("every input of an operator that is not a build-first hash join is followed")
  {
    auto const first  = graph.filter();
    auto const second = graph.filter();
    auto const third  = graph.filter();
    auto& many_inputs = graph.plain();  // A UNION, nested-loop join, or delim join
    graph.pipeline({&many_inputs});
    graph.connect(many_inputs, "union_0", graph.scan(first));
    graph.connect(many_inputs, "union_1", graph.scan(second));
    graph.connect(many_inputs, "union_2", graph.scan(third));

    CHECK(channels_of(op::started_consumers(many_inputs)) ==
          sorted({first.channel.get(), second.channel.get(), third.channel.get()}));
  }

  SECTION("stacked build-first joins stop at the first one on each probe path")
  {
    auto const upper_build = graph.filter();
    auto const lower_build = graph.filter();
    auto const lower_probe = graph.filter();
    auto lower             = wire_join(graph, graph.scan(lower_build), graph.scan(lower_probe));
    auto upper             = wire_join(graph, graph.scan(upper_build), lower.output);

    auto const started = op::started_consumers(*upper.probe_concat);
    CHECK(channels_of(started) == sorted({lower_build.channel.get()}));
  }

  SECTION("a plan deeper than the walk supports yields no answer")
  {
    auto const deep_scan           = graph.filter();
    auto producer                  = graph.scan(deep_scan);
    sirius_physical_operator* head = nullptr;
    for (int level = 0; level < 300; ++level) {
      head       = &graph.plain();
      auto layer = graph.pipeline({head});
      graph.connect(*head, "default", std::exchange(producer, std::move(layer)));
    }
    CHECK_FALSE(op::started_consumers(*head).has_value());
  }
}

//===----------------------------------------------------------------------===//
// The latch
//===----------------------------------------------------------------------===//

TEST_CASE("early_probe_activation activates at most once and stays closed", "[early_probe]")
{
  gpu_fixture gpu;
  auto layout = std::make_shared<controllable_pipeline>(/*finished_at_start=*/true);
  op::dynamic_filter_publication_session session;
  session.finalize_input();
  cucascade::shared_data_repository pending;
  cucascade::shared_data_repository deposited;
  auto const wiring = [&] {
    return early_probe_activation::wiring{.join_id         = 7,
                                          .has_filter_plan = false,
                                          .build_layout    = layout,
                                          .session         = &session,
                                          .pending_build   = &pending,
                                          .deposited_build = &deposited,
                                          .started         = {},
                                          .spaces          = gpu.spaces(),
                                          .stats           = &gpu.stats};
  };
  early_probe_activation activation;

  SECTION("an unbound object is ineligible and ignores every call")
  {
    CHECK(activation.last_verdict() == activation_verdict::ineligible);
    CHECK_FALSE(activation.claim(nullptr));
    activation.close();
    CHECK_FALSE(activation.armed());
    CHECK_FALSE(activation.activated());
    CHECK(gpu.stats.early_probe_activations_closed.load() == 0);
  }

  SECTION("a bound object activates on the first claim that finds every condition true")
  {
    activation.bind(wiring());
    CHECK(activation.armed());
    CHECK(activation.last_verdict() == activation_verdict::build_layout_pending);
    layout->finished = false;
    CHECK_FALSE(activation.claim(nullptr));
    CHECK(activation.armed());
    layout->finished = true;
    CHECK(activation.claim(nullptr));
    CHECK(activation.activated());
    CHECK(activation.last_verdict() == activation_verdict::open);
    // Later claims and a close change nothing.
    CHECK_FALSE(activation.claim(nullptr));
    activation.close();
    CHECK(activation.activated());
    CHECK(gpu.stats.early_probe_activations.load() == 1);
    CHECK(gpu.stats.early_probe_activations_closed.load() == 0);
  }

  SECTION("a close before the conditions hold wins for good")
  {
    activation.bind(wiring());
    layout->finished = false;
    CHECK_FALSE(activation.claim(nullptr));
    activation.close();
    activation.close();
    layout->finished = true;
    CHECK_FALSE(activation.claim(nullptr));
    CHECK_FALSE(activation.activated());
    CHECK(activation.last_verdict() == activation_verdict::build_layout_pending);
    CHECK(gpu.stats.early_probe_activations.load() == 0);
    CHECK(gpu.stats.early_probe_activations_closed.load() == 1);
  }
}

//===----------------------------------------------------------------------===//
// The join's hint
//===----------------------------------------------------------------------===//

TEST_CASE("a hash join names its probe producer once Build Layout Completion and its session allow",
          "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
  REQUIRE(wired.join().early_probe_state().armed());
  // The join asks to be requested again when its build PARTITION's pipeline finishes.
  REQUIRE(wired.tree.build_partition->pipeline_close_requests().size() == 1);
  CHECK(wired.tree.build_partition->pipeline_close_requests().front() == &wired.join());
  wired.enter_build_probe();

  SECTION("layout first, then the session")
  {
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() ==
          activation_verdict::build_layout_pending);
    wired.build_layout->finished = true;
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::session_pending);
    wired.join().dynamic_filter_session().finalize_input();
  }
  SECTION("the session first, then the layout")
  {
    wired.join().dynamic_filter_session().finalize_input();
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() ==
          activation_verdict::build_layout_pending);
    wired.build_layout->finished = true;
  }

  // The first request after both hold names the probe producer; every later one names the build
  // producer again, as without Early Probe Activation, so the build is never left unrequested.
  CHECK(wired.asked_producer() == wired.probe_concat);
  CHECK(wired.join().early_probe_state().activated());
  CHECK(wired.asked_producer() == wired.build_concat);
  CHECK(wired.asked_producer() == wired.build_concat);
  CHECK(gpu.stats.early_probe_activations.load() == 1);
  CHECK(gpu.stats.early_probe_activations_closed.load() == 0);
}

TEST_CASE("a pending Producer on a Started Consumer's Channel holds the join until it is Terminal",
          "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto const probe_scan = graph.filter();
  // `other` publishes into the scan this join's probe side starts; it sits elsewhere in the plan.
  auto other      = wire_join(graph,
                         graph.scan(),
                         graph.scan(),
                              {.filter_plan = plan_publishing_to(gpu, probe_scan.channel)});
  auto probe_side = graph.scan(probe_scan);
  auto wired      = wire_join(graph, graph.scan(), probe_side);
  other.join().seal_dynamic_filter_plan();
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
  wired.enter_build_probe();

  // The other join's Construction Site asks this join again when its pipeline finishes.
  auto const wakes = other.tree.build_partition->pipeline_close_requests();
  CHECK(std::ranges::find(wakes, static_cast<sirius_physical_operator*>(&wired.join())) !=
        wakes.end());

  wired.complete_build_layout();
  CHECK(wired.asked_producer() == wired.build_concat);
  CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::channels_pending);

  SECTION("the other Producer becomes Terminal without a filter")
  {
    other.complete_build_layout();
    CHECK(wired.asked_producer() == wired.probe_concat);
  }
  SECTION("the scan's pipeline finishes first, so its Channel no longer matters")
  {
    probe_side->finished = true;
    CHECK(wired.asked_producer() == wired.probe_concat);
  }
  SECTION("the build is deposited first, so Ordinary Probe Activation takes over")
  {
    wired.deposited_build->add_data_batch(gpu.batch(8), 0);
    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK_FALSE(wired.join().early_probe_state().activated());
    CHECK_FALSE(wired.join().early_probe_state().armed());
    CHECK(gpu.stats.early_probe_activations_closed.load() == 1);
    other.complete_build_layout();
    CHECK(gpu.stats.early_probe_activations.load() == 0);
  }
}

TEST_CASE("a Producer in the join's own probe subtree does not hold it", "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto const lower_probe_scan = graph.filter();
  // The lower join publishes into a scan on its own probe side, and will do so only after the
  // upper join has started its probe side: waiting for it would wait forever.
  auto lower = wire_join(graph,
                         graph.scan(),
                         graph.scan(lower_probe_scan),
                         {.filter_plan = plan_publishing_to(gpu, lower_probe_scan.channel)});
  auto upper = wire_join(graph, graph.scan(), lower.output);
  lower.join().seal_dynamic_filter_plan();
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
  upper.enter_build_probe();
  CHECK(upper.join().early_probe_state().started().empty());
  CHECK(lower.tree.build_partition->pipeline_close_requests().size() == 1);

  upper.complete_build_layout();
  REQUIRE_FALSE(lower_probe_scan.channel->terminal());
  CHECK(upper.asked_producer() == upper.probe_concat);
}

TEST_CASE("a join whose session ended without a filter is still activated early", "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto const target = graph.filter();
  auto wired        = wire_join(graph,
                         graph.scan(),
                         graph.scan(target),
                                {.filter_plan = plan_publishing_to(gpu, target.channel)});
  wired.join().seal_dynamic_filter_plan();
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
  wired.enter_build_probe();
  auto& session = wired.join().dynamic_filter_session();

  SECTION("a declined build") { session.decline(op::construction_decline::INPUT_SHAPE); }
  SECTION("a cancelled publication") { session.cancel(); }
  SECTION("an empty attempt") {}

  wired.complete_build_layout();
  CHECK(wired.asked_producer() == wired.probe_concat);
  CHECK(target.channel->terminal());
  CHECK_FALSE(target.channel->has_filters());
}

TEST_CASE("the mode decides which joins are armed", "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto const target = graph.filter();

  SECTION("filter_joins arms a join with a Publication Plan and leaves the others alone")
  {
    auto with_plan = wire_join(graph,
                               graph.scan(),
                               graph.scan(target),
                               {.filter_plan = plan_publishing_to(gpu, target.channel)},
                               early_probe_mode::filter_joins);
    auto without_plan =
      wire_join(graph, graph.scan(), graph.scan(), {}, early_probe_mode::filter_joins);
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
    CHECK(with_plan.join().early_probe_state().armed());
    CHECK_FALSE(without_plan.join().early_probe_state().armed());
    CHECK(without_plan.join().early_probe_state().last_verdict() == activation_verdict::ineligible);
    CHECK(without_plan.tree.build_partition->pipeline_close_requests().empty());

    without_plan.enter_build_probe();
    without_plan.complete_build_layout();
    CHECK(without_plan.asked_producer() == without_plan.build_concat);
    CHECK(without_plan.asked_producer() == without_plan.build_concat);
  }

  SECTION("off arms nothing and registers no Closure Wake")
  {
    auto wired = wire_join(graph,
                           graph.scan(),
                           graph.scan(target),
                           {.filter_plan = plan_publishing_to(gpu, target.channel)},
                           early_probe_mode::off);
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
    CHECK_FALSE(wired.join().early_probe_state().armed());
    CHECK(wired.tree.build_partition->pipeline_close_requests().empty());
    wired.enter_build_probe();
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(gpu.stats.early_probe_activations.load() == 0);
    CHECK(gpu.stats.early_probe_activations_closed.load() == 0);
  }
}

TEST_CASE("join shapes outside Early Probe Activation are never armed", "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto const join_type = GENERATE(duckdb::JoinType::MARK,
                                  duckdb::JoinType::RIGHT,
                                  duckdb::JoinType::RIGHT_SEMI,
                                  duckdb::JoinType::RIGHT_ANTI);
  auto wired           = wire_join(graph, graph.scan(), graph.scan(), {.join_type = join_type});
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
  CHECK_FALSE(wired.join().early_probe_state().armed());
  CHECK(wired.tree.build_partition->pipeline_close_requests().empty());
}

TEST_CASE("an armed join that never waits for a build is closed, not activated", "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto wired = wire_join(graph, graph.scan(), graph.scan());
  op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);

  SECTION("an empty build never negotiates BUILD_PROBE, so the hint never asks")
  {
    wired.complete_build_layout();
    wired.build_delivery->finished = true;
    // STANDARD mode with a finished, empty build: the probe producer is named the ordinary way.
    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK(wired.join().early_probe_state().armed());
    wired.join().finalize_operator();
    CHECK_FALSE(wired.join().early_probe_state().armed());
    CHECK_FALSE(wired.join().early_probe_state().activated());
  }

  SECTION("a probe side that has already finished is not named again")
  {
    wired.enter_build_probe();
    wired.complete_build_layout();
    wired.probe_delivery->finished = true;
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().armed());
  }

  CHECK(gpu.stats.early_probe_activations.load() == 0);
}

TEST_CASE("Memory Admission refuses a join whose build would not leave room, and is read again",
          "[early_probe]")
{
  gpu_fixture gpu;
  plan graph;
  auto wired       = wire_join(graph, graph.scan(), graph.scan());
  auto const batch = gpu.batch(1 << 16);  // 512 KiB resident on the GPU
  auto const bytes = batch->to_read_only().get_data()->get_uncompressed_data_size_in_bytes();
  REQUIRE(bytes >= (std::size_t{1} << 19));
  auto const used = gpu.used();
  REQUIRE(used >= bytes);

  SECTION("a pending batch needs two more copies; once its CONCAT claimed it the join is admitted")
  {
    // Room for the usage and one more copy, not two.
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(used + bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();

    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::memory_refused);
    CHECK(wired.asked_producer() == wired.build_concat);

    REQUIRE(wired.pending_build->pop_next_data_batch_with_position(0).first != nullptr);
    CHECK(wired.asked_producer() == wired.probe_concat);
  }

  SECTION("exactly enough room admits")
  {
    op::wire_early_probe_activation(
      graph.all_pipelines(), gpu.spaces(used + 2 * bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.probe_concat);
  }

  SECTION("a refused join falls back to Ordinary Probe Activation")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(0), &gpu.stats);
    wired.enter_build_probe();
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::memory_refused);
    wired.deposited_build->add_data_batch(batch, 0);
    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK_FALSE(wired.join().early_probe_state().activated());
    CHECK(gpu.stats.early_probe_activations_closed.load() == 1);
  }

  SECTION("a batch a writer holds cannot be measured, so the join is refused for now")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    {
      auto const writer = batch->to_mutable();
      CHECK(wired.asked_producer() == wired.build_concat);
      CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::memory_refused);
    }
    CHECK(wired.asked_producer() == wired.probe_concat);
  }

  SECTION("without a GPU to measure, Memory Admission cannot be shown")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), {}, &gpu.stats);
    wired.enter_build_probe();
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.join().early_probe_state().last_verdict() == activation_verdict::memory_refused);
  }
}
