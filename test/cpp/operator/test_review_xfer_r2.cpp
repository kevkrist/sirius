// REVIEW ONLY (review/xfer-r2), not for the PR: adversarial probes G1-G6 for the round-2 restructure
// (manager-owned host OR helper threads, islands at try_create, publication{crossed_host, degraded}).
#include "dynamic_filter_accumulation_test_utils.hpp"
#include "memory/host_or.hpp"
#include "memory/sirius_memory_reservation_manager.hpp"
#include "op/dynamic_filter/detail/accumulated_bloom_builder.hpp"
#include "op/dynamic_filter/detail/union_transfer.hpp"
#include "unite_test_utils.hpp"

#include <rmm/cuda_device.hpp>
#include <rmm/cuda_stream.hpp>

#include <catch.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace acc      = sirius::test::accumulation;
namespace ut       = sirius::test::unite;
using builder_type = sirius::op::detail::accumulated_bloom_builder;
using manager_type = sirius::memory::sirius_memory_reservation_manager;
using sirius::op::detail::union_shape;
constexpr std::size_t kib = 1024;

bool lacks(std::size_t devices)
{
  if (static_cast<std::size_t>(acc::visible_gpus()) >= devices) { return false; }
  WARN("needs " << devices << " GPUs; skipping");
  return true;
}

std::size_t helper_thread_count()
{
  std::size_t count = 0;
  std::error_code ignored;
  for (std::filesystem::directory_iterator task{"/proc/self/task", ignored}, end;
       !ignored && task != end;
       task.increment(ignored)) {
    std::string name;
    std::getline(std::ifstream{task->path() / "comm"}, name);
    count += name == "host-or";
  }
  return count;
}

std::size_t settled_helper_thread_count(std::size_t want)
{
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  auto count          = helper_thread_count();
  while (count != want && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds{2});
    count = helper_thread_count();
  }
  return count;
}

/// `rounds` direct unites of own arrays over the fixture's GPUs; returns the first failure text.
std::string unite_rounds(acc::fixture const& fixture,
                         sirius::memory::host_or_workers* workers,
                         std::size_t thread,
                         std::size_t rounds,
                         std::atomic<bool> const* keep_going = nullptr)
{
  try {
    auto const devices = fixture.spaces.size();
    auto const all     = ut::refinements(ut::real_islands(fixture));
    ut::gpu_arrays data{
      fixture, {{3 * 512 * kib + 32, 512 * kib}, {0, 16}, {48, 16}}, 0xabc + thread};
    for (std::size_t round = 0; round < rounds && (!keep_going || keep_going->load()); ++round) {
      auto const mask     = static_cast<unsigned>((thread * 7 + round * 5) % (1U << devices));
      auto const root     = (thread + round) % devices;
      auto const& islands = all[(thread + 3 * round) % all.size()];
      data.reset(mask, std::chrono::microseconds{(round % 3) * 300});
      auto const report = data.unite(islands, mask, root, round % 4 == 3 ? nullptr : workers);
      if (!report) { return "refused at round " + std::to_string(round); }
      if (auto difference = data.difference(data.expected(mask)); !difference.empty()) {
        return "inexact, thread " + std::to_string(thread) + " round " + std::to_string(round) +
               " islands " + ut::describe(islands) + " mask " + std::to_string(mask) + " root " +
               std::to_string(root) + ": " + difference;
      }
    }
  } catch (std::exception const& error) {
    return std::string{"exception: "} + error.what();
  }
  return {};
}
}  // namespace

TEST_CASE("G1 concurrent unites share the helper threads their memory manager owns",
          "[review_r2][g1][multi_gpu]")
{
  if (lacks(4)) { return; }
  acc::fixture fixture({.devices = 4});
  auto* const workers = manager_type::host_or_workers_of(fixture.gpu(0));
  if (workers == nullptr) {
    WARN("the manager started no helper thread (one island or few CPUs); skipping");
    return;
  }
  for (int device = 1; device < 4; ++device) {
    REQUIRE(manager_type::host_or_workers_of(fixture.gpu(device)) == workers);
  }
  constexpr std::size_t threads = 6;
  std::vector<std::string> failures(threads);
  {
    std::vector<std::jthread> pool;
    for (std::size_t index = 0; index < threads; ++index) {
      pool.emplace_back([&, index] { failures[index] = unite_rounds(fixture, workers, index, 25); });
    }
  }
  for (auto const& failure : failures) {
    CHECK(failure == "");
  }
}

TEST_CASE("G2 two memory managers alive at once own separate helper threads",
          "[review_r2][g2][multi_gpu]")
{
  if (lacks(4)) { return; }
  auto const before = settled_helper_thread_count(0);
  auto outer        = std::make_unique<acc::fixture>(acc::fixture_options{.devices = 4});
  auto* const first = manager_type::host_or_workers_of(outer->gpu(0));
  if (first == nullptr) {
    WARN("the manager started no helper thread; skipping");
    return;
  }
  auto const one_set = settled_helper_thread_count(before + first->max_parts() - 1);
  CHECK(one_set == before + first->max_parts() - 1);
  std::string outer_failure, inner_failure;
  std::atomic<bool> keep_going{true};
  {
    // The outer manager keeps working while a second one is built, used and destroyed.
    std::jthread busy{[&] { outer_failure = unite_rounds(*outer, first, 0, 100000, &keep_going); }};
    for (int cycle = 0; cycle < 3; ++cycle) {
      acc::fixture inner({.devices = 4});
      auto* const second = manager_type::host_or_workers_of(inner.gpu(0));
      REQUIRE(second != nullptr);
      CHECK(second != first);
      CHECK(manager_type::host_or_workers_of(outer->gpu(3)) == first);
      CHECK(settled_helper_thread_count(one_set + second->max_parts() - 1) ==
            one_set + second->max_parts() - 1);
      auto const failure = unite_rounds(inner, second, 1 + cycle, 12);
      if (inner_failure.empty()) { inner_failure = failure; }
    }
    keep_going = false;
  }
  CHECK(outer_failure == "");
  CHECK(inner_failure == "");
  CHECK(manager_type::host_or_workers_of(outer->gpu(0)) == first);
  CHECK(settled_helper_thread_count(one_set) == one_set);
  CHECK(unite_rounds(*outer, first, 5, 6) == "");
  outer.reset();
  CHECK(settled_helper_thread_count(before) == before);
}

TEST_CASE("G4 a refused island grouping leaves nothing behind", "[review_r2][g4][multi_gpu]")
{
  auto const devices = GENERATE(std::size_t{2}, std::size_t{4});
  if (lacks(devices)) { return; }
  acc::fixture fixture({.devices = devices});
  auto const real     = ut::real_islands(fixture);
  auto const geometry = acc::bloom_geometry(2'097'153);
  auto const baseline = fixture.allocated_bytes();
  std::vector<std::vector<std::uint8_t>> bad;
  bad.emplace_back(devices - 1, std::uint8_t{0});  // too few ids
  {
    auto ids = real;
    ids.push_back(9);  // too many ids
    bad.push_back(ids);
  }
  if (std::ranges::any_of(real, [](auto id) { return id != 0; })) {
    bad.emplace_back(devices, std::uint8_t{0});  // joins GPUs of different islands
    auto ids   = real;
    ids.back() = ids.front();  // joins one GPU to the wrong island
    bad.push_back(ids);
  }
  for (int round = 0; round < 40; ++round) {
    for (auto const& ids : bad) {
      CAPTURE(round, ut::describe(ids));
      using builder = builder_type;
      std::vector<builder::key> keys{{0, cudf::data_type{cudf::type_id::INT32}},
                                     {1, cudf::data_type{cudf::type_id::INT64}}};
      REQUIRE_THROWS_AS(builder::try_create(std::move(keys), geometry, fixture.spaces, ids),
                        sirius::op::detail::accumulation_invariant_error);
      REQUIRE(fixture.allocated_bytes() == baseline);
    }
  }
  // Leases and streams came back too: the same builder can still be created and published.
  // Labels need not be dense: the real islands under other names are accepted.
  auto renamed = real;
  for (auto& id : renamed) {
    id = static_cast<std::uint8_t>(250 - 3 * id);
  }
  for (int round = 0; round < 3; ++round) {
    auto builder = acc::make_builder(fixture, geometry, 2, round == 2 ? renamed : real);
    std::vector<acc::batch_ptr> batches;
    for (std::size_t device = 0; device < devices; ++device) {
      batches.push_back(fixture.make_batch(
        static_cast<int>(device), static_cast<std::int64_t>(1000 * device), 100));
      acc::add_to_builder(builder, fixture, batches.back());
    }
    auto const expected = acc::partial_union(builder, 2, devices);
    rmm::cuda_set_device_raii guard{rmm::cuda_device_id{0}};
    auto const published = builder.finish(
      rmm::cuda_device_id{0}, fixture.publication_stream(0), fixture.gpu(0).get_default_allocator());
    REQUIRE(published);
    CHECK_FALSE(published->degraded);
    CHECK(published->crossed_host == std::ranges::any_of(real, [](auto id) { return id != 0; }));
    acc::require_exact_union(published->filters, expected, devices);
  }
}

TEST_CASE("G5 builders of one manager finish concurrently on different roots",
          "[review_r2][g5][multi_gpu]")
{
  if (lacks(4)) { return; }
  acc::fixture fixture({.devices = 4});
  auto const geometry = acc::bloom_geometry(2'097'153);
  constexpr std::size_t count = 4;
  for (int round = 0; round < 6; ++round) {
    std::vector<builder_type> builders;
    std::vector<std::vector<acc::batch_ptr>> batches(count);
    std::vector<std::vector<std::vector<std::byte>>> expected;
    for (std::size_t index = 0; index < count; ++index) {
      builders.push_back(acc::make_builder(
        fixture, geometry, 2, round % 2 == 0 ? std::span<std::uint8_t const>{}
                                             : std::span{acc::separate_gpus}.first(4)));
      for (std::size_t device = 0; device < 4; ++device) {
        if (((index + device + round) & 1U) == 0 && device != index) { continue; }
        batches[index].push_back(fixture.make_batch(
          static_cast<int>(device), static_cast<std::int64_t>(1000 * device + 77 * index), 100));
        acc::add_to_builder(builders[index], fixture, batches[index].back());
      }
      expected.push_back(acc::partial_union(builders[index], 2, 4));
    }
    std::vector<std::optional<builder_type::publication>> published(count);
    std::vector<std::string> errors(count);
    {
      std::vector<std::jthread> pool;
      for (std::size_t index = 0; index < count; ++index) {
        pool.emplace_back([&, index] {
          try {
            auto const device = static_cast<int>(index);
            rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
            published[index] = builders[index].finish(rmm::cuda_device_id{device},
                                                      fixture.publication_stream(device),
                                                      fixture.gpu(device).get_default_allocator());
          } catch (std::exception const& error) {
            errors[index] = error.what();
          }
        });
      }
    }
    for (std::size_t index = 0; index < count; ++index) {
      CAPTURE(round, index);
      REQUIRE(errors[index] == "");
      REQUIRE(published[index]);
      CHECK_FALSE(published[index]->degraded);
      acc::require_exact_union(published[index]->filters, expected[index], 4);
    }
  }
}

TEST_CASE("G6 a memory manager destroyed right after a publication leaves no helper thread",
          "[review_r2][g6][multi_gpu]")
{
  if (lacks(4)) { return; }
  auto const before   = settled_helper_thread_count(0);
  auto const geometry = acc::bloom_geometry(2'097'153);
  for (int round = 0; round < 12; ++round) {
    CAPTURE(round);
    {
      acc::fixture fixture({.devices = 4});
      auto builder = acc::make_builder(fixture, geometry, 2);
      std::vector<acc::batch_ptr> batches;
      for (std::size_t device = 0; device < 4; ++device) {
        batches.push_back(
          fixture.make_batch(static_cast<int>(device), static_cast<std::int64_t>(device), 100));
        acc::add_to_builder(builder, fixture, batches.back());
      }
      auto const expected = acc::partial_union(builder, 2, 4);
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{round % 4}};
      auto const published = builder.finish(rmm::cuda_device_id{round % 4},
                                            fixture.publication_stream(round % 4),
                                            fixture.gpu(round % 4).get_default_allocator());
      REQUIRE(published);
      acc::require_exact_union(published->filters, expected, 4);
      // The helpers are inside their half-millisecond polling window when the manager goes.
    }
    CHECK(settled_helper_thread_count(before) == before);
  }
}
