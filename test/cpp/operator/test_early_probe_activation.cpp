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
 * @brief Early Probe Activation: the pure decisions.
 */

#include "op/early_probe_activation.hpp"

#include <catch.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <span>

namespace {

namespace op = sirius::op;
using op::activation_verdict;
using op::early_probe_mode;
using op::gpu_headroom;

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
