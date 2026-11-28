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

#include "memory/host_or.hpp"
#include "op/dynamic_filter/detail/union_transfer.hpp"
#include "op/dynamic_filter/dynamic_filter_replica_reservation.hpp"
#include "unite_test_utils.hpp"

#include <rmm/cuda_device.hpp>
#include <rmm/resource_ref.hpp>

#include <catch.hpp>
#include <cucascade/memory/fixed_size_host_memory_resource.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace acc = sirius::test::accumulation;
namespace ut  = sirius::test::unite;
using sirius::op::detail::tracked_replica_allocation_bytes;
using sirius::op::detail::union_report;
using sirius::op::detail::union_shape;

constexpr std::size_t kib = 1024;

bool lacks_gpus(std::size_t devices)
{
  if (static_cast<std::size_t>(acc::visible_gpus()) >= devices) { return false; }
  WARN("test needs " << devices << " GPUs; skipping");
  return true;
}

/// Arrays of different sizes: empty ones first, in the middle and last; one chunk; 37 chunks of
/// one 16-byte word; short last chunks; and chunks of `largest_chunk` bytes, which set the slot
/// size of the whole call.
std::vector<union_shape> mixed_shapes(std::size_t largest_chunk)
{
  return {{0, 16},
          {16, 16},
          {16 * 37, 16},
          {4096 + 16, 4096},
          {0, 1024 * kib},
          {1024 * kib, 256 * kib},
          {48, 1024 * kib},
          {2 * largest_chunk + 48, largest_chunk},
          {0, 16}};
}

/// The island ids of the two-pair machine after `unite` split the islands of the GPUs in `split`.
std::vector<std::uint8_t> split_pairs(std::array<bool, 2> split)
{
  std::vector<std::uint8_t> ids{0, 0, 1, 1};
  if (split[0]) { ids[1] = 2; }
  if (split[1]) { ids[3] = 3; }
  return ids;
}
}  // namespace

TEST_CASE(
  "unite is exact and holds the documented workspace for every grouping, contribution and "
  "root",
  "[dynamic_filter][unite][multi_gpu]")
{
  auto const devices = GENERATE(std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{4});
  if (lacks_gpus(devices)) { return; }
  acc::fixture fixture({.devices = devices});
  auto const real = ut::real_islands(fixture);
  // A chunk of two and a half pinned blocks, so that one host slot spans three.
  auto const block = fixture.spaces[0]
                       .get_host_staging_space()
                       .get_memory_resource_of<cucascade::memory::Tier::HOST>()
                       ->get_block_size();
  auto const largest = std::min<std::size_t>(block * 5 / 2 / 16 * 16, 3 * 1024 * kib);
  ut::gpu_arrays data{fixture, mixed_shapes(largest), 0x5eed + devices};
  sirius::memory::host_or_workers workers{4};
  sirius::memory::inline_host_or_executor inline_or;
  std::size_t calls = 0;
  for (auto const& islands : ut::refinements(real)) {
    for (std::size_t root = 0; root < devices; ++root) {
      for (unsigned mask = 0; mask < (1U << devices); ++mask, ++calls) {
        CAPTURE(devices, ut::describe(islands), root, mask);
        auto* const host       = data.host(root);
        auto const host_before = host->get_total_allocated_bytes();
        auto const baseline    = fixture.allocated_bytes();
        // Every third call finds the arrays already complete; the others find their content still
        // queued behind a pause.
        data.reset(mask, std::chrono::microseconds{(calls % 3) * 700});
        auto const report = calls % 2 == 0 ? data.unite(islands, mask, root, workers)
                                           : data.unite(islands, mask, root, inline_or);
        REQUIRE(report);
        CHECK_FALSE(report->degraded);
        CHECK(ut::workspace_difference(
                *report, ut::expect_workspace(islands, mask, root, data.shapes(), block)) == "");
        CHECK(data.streams_idle());
        CHECK(host->get_total_allocated_bytes() == host_before);
        CHECK(fixture.allocated_bytes() == baseline);
        CHECK(data.difference(data.expected(mask)) == "");
      }
    }
  }
}

TEST_CASE("unite is exact for arrays of no bytes, one word and odd chunk sizes",
          "[dynamic_filter][unite][multi_gpu]")
{
  if (lacks_gpus(2)) { return; }
  auto const devices = std::min<std::size_t>(4, static_cast<std::size_t>(acc::visible_gpus()));
  acc::fixture fixture({.devices = devices});
  auto const real = ut::real_islands(fixture);
  sirius::memory::host_or_workers workers{8};
  auto const shapes = GENERATE(std::vector<union_shape>{},
                               std::vector<union_shape>{{0, 16}},
                               std::vector<union_shape>{{16, 16}},
                               std::vector<union_shape>{{16, 1024 * kib}},
                               std::vector<union_shape>{{32, 16}},
                               std::vector<union_shape>{{48, 16}},
                               std::vector<union_shape>{{0, 16}, {16, 32}, {0, 16}},
                               // Neither the chunk nor the array is a multiple of the 64 bytes at
                               // which a host OR is cut into parts.
                               std::vector<union_shape>{{1024 * kib + 16, 512 * kib + 16}},
                               std::vector<union_shape>{{2048 * kib - 16, 300 * kib + 48}});
  ut::gpu_arrays data{fixture, shapes, 77};
  auto const block = data.host(0)->get_block_size();
  for (auto const& islands : ut::refinements(real)) {
    for (std::size_t root = 0; root < devices; ++root) {
      for (unsigned mask = 0; mask < (1U << devices); ++mask) {
        CAPTURE(shapes.size(), ut::describe(islands), root, mask);
        data.reset(mask, std::chrono::microseconds{300});
        auto const report = data.unite(islands, mask, root, workers);
        REQUIRE(report);
        CHECK(ut::workspace_difference(
                *report, ut::expect_workspace(islands, mask, root, data.shapes(), block)) == "");
        CHECK(data.streams_idle());
        CHECK(data.difference(data.expected(mask)) == "");
      }
    }
  }
}

TEST_CASE("the workspace of four GPUs in two pairs and of four separate GPUs, spelled out",
          "[dynamic_filter][unite][multi_gpu]")
{
  if (lacks_gpus(4)) { return; }
  acc::fixture fixture({.devices = 4});
  // Three chunks of 256 KiB per array: two chunks are in flight.
  constexpr std::size_t chunk = 256 * kib;
  ut::gpu_arrays data{fixture, {{3 * chunk, chunk}, {2 * chunk + 32, chunk}}, 5};
  sirius::memory::host_or_workers workers{4};
  auto const block   = data.host(0)->get_block_size();
  auto const slot    = (chunk + block - 1) / block * block;
  auto const scratch = [](std::size_t sources) {
    return tracked_replica_allocation_bytes(2 * sources * chunk);
  };
  struct expectation {
    std::vector<std::uint8_t> islands;
    unsigned mask;
    std::size_t root;
    std::uint8_t host_inputs;
    bool peer_copies;
    std::size_t window_slots;  // Pinned chunk slots per chunk in flight
    std::vector<std::size_t> device_scratch_bytes;
  };
  std::vector<std::uint8_t> const pairs{0, 0, 1, 1};
  std::vector<std::uint8_t> const separate{0, 1, 2, 3};
  std::vector<expectation> const expectations{
    // Both pairs merge one source and exchange through the host: two inputs and the OR output.
    {pairs, 0b1111, 0, 2, true, 3, {scratch(1), 0, scratch(1), 0}},
    // The root leads its pair; the other pair is led by its first GPU.
    {pairs, 0b1111, 3, 2, true, 3, {scratch(1), 0, 0, scratch(1)}},
    // The root contributes nothing but still merges its pair's contributor.
    {pairs, 0b0010, 0, 1, true, 1, {scratch(1), 0, 0, 0}},
    // The far pair is led by its only contributor, which needs no scratch.
    {pairs, 0b1000, 0, 1, true, 1, {0, 0, 0, 0}},
    {pairs, 0b0110, 0, 2, true, 3, {scratch(1), 0, 0, 0}},
    {separate, 0b1111, 1, 4, false, 5, {0, 0, 0, 0}},
    {separate, 0b0101, 0, 2, false, 3, {0, 0, 0, 0}},
    {separate, 0b0100, 0, 1, false, 1, {0, 0, 0, 0}}};
  auto const real = ut::real_islands(fixture);
  for (auto const& expected : expectations) {
    CAPTURE(ut::describe(expected.islands), expected.mask, expected.root);
    // The oracle the other tests use agrees with the numbers written here.
    auto const derived =
      ut::expect_workspace(expected.islands, expected.mask, expected.root, data.shapes(), block);
    CHECK(derived.host_inputs == expected.host_inputs);
    CHECK(derived.peer_copies == expected.peer_copies);
    CHECK(derived.window_chunks == 2);
    CHECK(derived.host_window_bytes == 2 * expected.window_slots * slot);
    CHECK(derived.device_scratch_bytes == expected.device_scratch_bytes);
    if (expected.islands == pairs && real != pairs) {
      WARN(
        "GPUs are not in the pairs {0,1} and {2,3}; the pair expectations only check the "
        "oracle");
      continue;
    }
    data.reset(expected.mask);
    auto const report = data.unite(expected.islands, expected.mask, expected.root, workers);
    REQUIRE(report);
    CHECK_FALSE(report->degraded);
    CHECK(report->islands == (expected.islands == pairs ? 2 : 4));
    CHECK(report->host_inputs == expected.host_inputs);
    CHECK(report->peer_copies == expected.peer_copies);
    CHECK(report->window_chunks == 2);
    CHECK(report->host_window_bytes == 2 * expected.window_slots * slot);
    CHECK(report->device_scratch_bytes == expected.device_scratch_bytes);
    CHECK(data.difference(data.expected(expected.mask)) == "");
  }
}

TEST_CASE("unite stays exact when device scratch and pinned memory are refused together",
          "[dynamic_filter][unite][multi_gpu]")
{
  if (lacks_gpus(4)) { return; }
  acc::fixture fixture({.devices = 4});
  if (ut::real_islands(fixture) != std::vector<std::uint8_t>{0, 0, 1, 1}) {
    WARN("test needs the GPU pairs {0,1} and {2,3}; skipping");
    return;
  }
  // Bit 0: the root's scratch; bit 1: the other pair's scratch lease; bit 2: the pinned pool has
  // room for five chunk slots only.
  auto const refuse             = GENERATE(range(0U, 8U));
  auto const root               = GENERATE(std::size_t{0}, std::size_t{3});
  constexpr std::size_t largest = 1536 * kib;
  ut::gpu_arrays data{fixture, mixed_shapes(largest), 4242};
  sirius::memory::host_or_workers workers{4};
  auto* const host      = data.host(root);
  auto const block      = host->get_block_size();
  auto const slot       = (largest + block - 1) / block * block;
  auto const root_pair  = root / 2;
  auto const other_pair = 1 - root_pair;
  for (unsigned mask : {0b1111U, 0b0101U, 0b1010U, 0b0110U, 0b0001U, 0b1000U, 0b1100U, 0b0011U}) {
    CAPTURE(refuse, root, mask);
    auto const contributes = [&](std::size_t member) { return (mask >> member & 1U) != 0; };
    // A pair needs scratch iff one of its GPUs other than its leader contributes: the root's pair
    // when the root's partner does, the other pair when both of its GPUs do.
    std::array<bool, 2> split{};
    split[root_pair] = (refuse & 1U) != 0 && contributes(root ^ 1U);
    split[other_pair] =
      (refuse & 2U) != 0 && contributes(2 * other_pair) && contributes(2 * other_pair + 1);
    auto expected = ut::expect_workspace(split_pairs(split), mask, root, data.shapes(), block);
    // Five free slots hold two chunks in flight of up to two slots each, and one chunk otherwise.
    auto const halved = (refuse & 4U) != 0 && expected.host_inputs >= 2;
    if (halved) {
      expected.window_chunks = 1;
      expected.host_window_bytes /= 2;
    }
    data.reset(mask, std::chrono::microseconds{500});
    auto const baseline = fixture.allocated_bytes();
    rmm::cuda_set_device_raii root_guard{rmm::cuda_device_id{static_cast<int>(root)}};
    // A task reservation that admits nothing more: while it lives, the root's scratch is refused.
    using reservation  = sirius::op::detail::scoped_replica_reservation;
    auto refusing_task = (refuse & 1U) != 0 ? reservation::try_acquire(
                                                fixture.gpu(static_cast<int>(root)),
                                                256,
                                                fixture.publication_stream(static_cast<int>(root)))
                                            : std::optional<reservation>{};
    std::optional<rmm::device_async_resource_ref> scratch;
    if ((refuse & 1U) != 0) {
      REQUIRE(refusing_task);
      scratch = refusing_task->allocator();
    }
    std::optional<union_report> report;
    {
      std::vector<decltype(fixture.gpu(0).make_reservation_or_null(0))> hogs;
      if ((refuse & 2U) != 0) {
        for (auto const device : {2 * other_pair, 2 * other_pair + 1}) {
          auto const gpu = static_cast<int>(device);
          hogs.push_back(fixture.gpu(gpu).make_reservation_or_null(fixture.reservable(gpu)));
          REQUIRE(hogs.back());
        }
      }
      decltype(host->reserve_upto(0)) reserved{};
      decltype(host->allocate_multiple_blocks(0)) taken{};
      if ((refuse & 4U) != 0) {
        reserved = host->reserve_upto(host->get_available_memory());
        REQUIRE(reserved);
        taken = host->allocate_multiple_blocks(host->get_available_memory() - 5 * slot);
      }
      auto const host_before = host->get_total_allocated_bytes();
      report                 = data.unite(ut::real_islands(fixture), mask, root, workers, scratch);
      CHECK(host->get_total_allocated_bytes() == host_before);
    }
    refusing_task.reset();
    REQUIRE(report);
    CHECK(report->degraded == (split[0] || split[1] || halved));
    CHECK(ut::workspace_difference(*report, expected) == "");
    CHECK(data.streams_idle());
    CHECK(fixture.allocated_bytes() == baseline);
    CHECK(data.difference(data.expected(mask)) == "");
  }
}

TEST_CASE(
  "concurrent unite calls with different roots and groupings share the workers and stay "
  "exact",
  "[dynamic_filter][unite][multi_gpu]")
{
  if (lacks_gpus(4)) { return; }
  acc::fixture fixture({.devices = 4});
  auto const groupings          = ut::refinements(ut::real_islands(fixture));
  constexpr std::size_t threads = 6;
  constexpr std::size_t rounds  = 40;
  constexpr unsigned everyone   = 0b1111;
  auto const workers            = sirius::memory::host_or_workers::shared();
  std::vector<std::string> failures(threads);
  {
    std::vector<std::jthread> callers;
    for (std::size_t index = 0; index < threads; ++index) {
      callers.emplace_back([&, index] {
        try {
          ut::gpu_arrays data{fixture, {{3 * 512 * kib + 32, 512 * kib}}, index};
          auto const want = data.expected(everyone);
          for (std::size_t round = 0; round < rounds; ++round) {
            auto const& islands = groupings[(index + round) % groupings.size()];
            data.reset(everyone);
            if (!data.unite(islands, everyone, index % 4, *workers)) {
              throw std::runtime_error{"refused"};
            }
            if (auto const where = data.difference(want); !where.empty()) {
              throw std::runtime_error{"round " + std::to_string(round) + " islands " +
                                       ut::describe(islands) + ": " + where};
            }
          }
        } catch (std::exception const& error) {
          failures[index] = error.what();
        }
      });
    }
  }
  for (auto const& failure : failures) {
    CHECK(failure == "");
  }
}
