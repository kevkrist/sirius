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

#include "op/dynamic_filter/dynamic_filter_publisher.hpp"
#include "op/dynamic_filter/dynamic_filter_stats.hpp"
#include "op/dynamic_filter/sirius_dynamic_filter.hpp"
#include "op/early_probe_activation.hpp"
#include "op/partition_placement.hpp"
#include "op/sirius_physical_concat.hpp"
#include "op/sirius_physical_hash_join.hpp"
#include "op/sirius_physical_partition.hpp"
#include "operator/early_probe_test_utils.hpp"
#include "operator/partitioned_join_test_utils.hpp"

#include <catch.hpp>
#include <cucascade/data/data_repository.hpp>

#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace {

namespace op = sirius::op;
using op::activation_verdict;
using op::early_probe_activation;
using op::early_probe_mode;
using op::gpu_headroom;
using op::sirius_physical_operator;
using sirius::test::early_probe::consumer;
using sirius::test::early_probe::gpu_fixture;
using sirius::test::early_probe::plan;
using sirius::test::early_probe::plan_publishing_to;
using sirius::test::early_probe::wire_join;
using sirius::test::operator_utils::controllable_pipeline;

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
    op::charge_build_batch(demand, gpus, 1, 1, 100);
    CHECK(demand == std::array<std::size_t, 3>{0, 200, 0});
  }
  SECTION("a batch on another GPU, or on none, also has to land")
  {
    op::charge_build_batch(demand, gpus, 1, 2, 100);
    op::charge_build_batch(demand, gpus, 0, std::nullopt, 10);
    CHECK(demand == std::array<std::size_t, 3>{30, 300, 0});
  }
  SECTION("an unpinned batch is charged to every GPU")
  {
    op::charge_build_batch(demand, gpus, std::nullopt, 2, 100);
    CHECK(demand == std::array<std::size_t, 3>{300, 300, 200});
  }
  SECTION("a batch placed on a GPU the query does not use is charged to every GPU")
  {
    op::charge_build_batch(demand, gpus, 7, std::nullopt, 1);
    CHECK(demand == std::array<std::size_t, 3>{3, 3, 3});
  }
  SECTION("sums saturate")
  {
    auto const huge = std::numeric_limits<std::size_t>::max();
    op::charge_build_batch(demand, gpus, 0, 0, huge);
    op::charge_build_batch(demand, gpus, 0, 0, 5);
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

  SECTION("a lower join that was never told which side starts first contributes both sides")
  {
    auto const build_scan = graph.filter();
    auto const probe_scan = graph.filter();
    auto lower =
      wire_join(graph, graph.scan(build_scan), graph.scan(probe_scan), {.bind_inputs = false});
    REQUIRE_FALSE(lower.join().build_first());
    auto& head = graph.plain();
    graph.pipeline({&head});
    graph.connect(head, "default", lower.output);

    CHECK(channels_of(op::started_consumers(head)) ==
          sorted({build_scan.channel.get(), probe_scan.channel.get()}));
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
  op::sirius_physical_concat build_concat({}, 0, /*concat_all=*/true);
  auto const wiring = [&] {
    return early_probe_activation::wiring{.join_id         = 7,
                                          .has_filter_plan = false,
                                          .build_layout    = layout,
                                          .session         = &session,
                                          .pending_build   = &pending,
                                          .build_concat    = &build_concat,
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

TEST_CASE("Memory Admission refuses a join whose build would not leave room, for good",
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
  auto const& latch = wired.join().early_probe_state();

  /// The build CONCAT creates its task, which takes the batch out of the repository.
  auto const claim_build_input = [&] {
    wired.build_concat->set_placement(wired.join().placement());
    auto input = wired.build_concat->get_next_task_input_data();
    REQUIRE(input != nullptr);
    REQUIRE(wired.pending_build->total_size() == 0);
    return input;
  };

  SECTION("a pending batch needs two more copies")
  {
    // Room for the usage and one more copy, not two.
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(used + bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();

    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(latch.last_verdict() == activation_verdict::memory_refused);
    CHECK_FALSE(latch.armed());
    CHECK(gpu.stats.early_probe_activations_closed.load() == 1);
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

  SECTION("a batch its CONCAT task holds is still owed its copies")
  {
    // Room for two more copies: enough for the batch while it waits in the repository, not for a
    // batch whose residency can no longer be read. It must not look free once it is claimed.
    op::wire_early_probe_activation(
      graph.all_pipelines(), gpu.spaces(used + 2 * bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    auto const held = claim_build_input();

    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(latch.last_verdict() == activation_verdict::memory_refused);
    CHECK_FALSE(latch.armed());
  }

  SECTION("a held batch is admitted when its landing and both copies fit")
  {
    op::wire_early_probe_activation(
      graph.all_pipelines(), gpu.spaces(used + 3 * bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    auto const held = claim_build_input();

    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK(latch.activated());
  }

  SECTION("a refusal is final: memory freed later does not activate the join early")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(used + bytes), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.build_concat);
    REQUIRE(latch.last_verdict() == activation_verdict::memory_refused);

    // Nothing is left to build, which would be admitted if the join were asked afresh.
    REQUIRE(wired.pending_build->pop_next_data_batch_with_position(0).first != nullptr);
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK_FALSE(latch.activated());

    // Ordinary Probe Activation follows at the deposit.
    wired.deposited_build->add_data_batch(batch, 0);
    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK_FALSE(latch.activated());
    CHECK(gpu.stats.early_probe_activations.load() == 0);
    CHECK(gpu.stats.early_probe_activations_closed.load() == 1);
  }

  SECTION("a batch a writer holds cannot be measured, so the join is measured again later")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), gpu.spaces(), &gpu.stats);
    wired.enter_build_probe();
    wired.pending_build->add_data_batch(batch, 0);
    wired.complete_build_layout();
    {
      auto const writer = batch->to_mutable();
      CHECK(wired.asked_producer() == wired.build_concat);
      CHECK(latch.last_verdict() == activation_verdict::memory_refused);
      CHECK(latch.armed());
    }
    CHECK(wired.asked_producer() == wired.probe_concat);
    CHECK(latch.activated());
  }

  SECTION("without a GPU to measure, Memory Admission cannot be shown")
  {
    op::wire_early_probe_activation(graph.all_pipelines(), {}, &gpu.stats);
    wired.enter_build_probe();
    wired.complete_build_layout();
    CHECK(wired.asked_producer() == wired.build_concat);
    CHECK(latch.last_verdict() == activation_verdict::memory_refused);
  }
}

TEST_CASE("memory_admission_spaces lists every GPU of the query or none", "[early_probe]")
{
  gpu_fixture gpu;
  auto const device = gpu.space->get_device_id();
  std::array<cucascade::memory::memory_space const*, 1> const gpu_spaces{gpu.space};
  cucascade::memory::gpu_memory_space_config configured;
  configured.device_id               = device;
  configured.memory_capacity         = gpu_fixture::capacity;
  configured.downgrade_stop_fraction = 0.5;
  std::vector<cucascade::memory::memory_space_config> const configs{
    cucascade::memory::host_memory_space_config{}, configured};

  SECTION("a GPU takes its capacity and spill-stop usage from its configuration")
  {
    auto const spaces = op::memory_admission_spaces(gpu_spaces, configs, std::array{device});
    REQUIRE(spaces.size() == 1);
    CHECK(spaces[0].space == gpu.space);
    CHECK(spaces[0].capacity_bytes == gpu_fixture::capacity);
    CHECK(spaces[0].stop_threshold_bytes == gpu_fixture::capacity / 2);
  }
  SECTION("a query on no GPU has none")
  {
    CHECK(op::memory_admission_spaces(gpu_spaces, configs, std::span<int const>{}).empty());
  }
  SECTION("one GPU without a memory space leaves no GPU, not the others")
  {
    CHECK(op::memory_admission_spaces(gpu_spaces, configs, std::array{device, device + 1}).empty());
  }
  SECTION("one GPU without a configuration leaves no GPU")
  {
    std::vector<cucascade::memory::memory_space_config> const host_only{
      cucascade::memory::host_memory_space_config{}};
    CHECK(op::memory_admission_spaces(gpu_spaces, host_only, std::array{device}).empty());
  }
}
