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
 * @file test_host_or_ownership.cpp
 * @brief Tests of when a `sirius_memory_reservation_manager` starts host OR helper threads: only
 * for GPUs in two or more islands, the one case in which a publication ORs on the host.
 */

#include "catch.hpp"
#include "memory/host_or.hpp"
#include "memory/peer_islands.hpp"
#include "memory/sirius_memory_reservation_manager.hpp"

#include <cuda_runtime_api.h>

#include <cucascade/memory/common.hpp>
#include <cucascade/memory/config.hpp>
#include <cucascade/memory/memory_space.hpp>
#include <sched.h>
#include <sys/types.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using cucascade::memory::Tier;
using sirius::memory::host_or_workers;
using manager_type = sirius::memory::sirius_memory_reservation_manager;

/// The ids of this process's threads named as `host_or_workers` names its helpers, in order.
std::vector<pid_t> helper_threads()
{
  std::vector<pid_t> threads;
  std::error_code ignored;
  for (std::filesystem::directory_iterator task{"/proc/self/task", ignored}, end;
       !ignored && task != end;
       task.increment(ignored)) {
    // A thread that exited since the listing has no name to read.
    std::string name;
    std::getline(std::ifstream{task->path() / "comm"}, name);
    if (name == "host-or") { threads.push_back(std::stoi(task->path().filename().string())); }
  }
  std::ranges::sort(threads);
  return threads;
}

/// `helper_threads` once it holds @p count threads or two seconds passed: a helper names itself
/// only after it started.
std::vector<pid_t> helper_threads_once(std::size_t count)
{
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
  auto threads        = helper_threads();
  while (threads.size() != count && std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds{1});
    threads = helper_threads();
  }
  return threads;
}

/// `helper_threads` once two listings 5 ms apart agree: a helper that an earlier test joined can
/// stay listed for a moment after the join returned.
std::vector<pid_t> settled_helper_threads()
{
  auto threads = helper_threads();
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds{5});
    auto again = helper_threads();
    if (again == threads) { return threads; }
    threads = std::move(again);
  }
}

/// The CPUs the thread @p thread may run on; the calling thread for 0.
std::vector<int> cpus_of(pid_t thread = 0)
{
  cpu_set_t set;
  CPU_ZERO(&set);
  REQUIRE(sched_getaffinity(thread, sizeof(set), &set) == 0);
  std::vector<int> cpus;
  for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
    if (CPU_ISSET(cpu, &set)) { cpus.push_back(cpu); }
  }
  return cpus;
}

/// A manager with one small GPU space on each of @p devices and nothing else.
std::unique_ptr<manager_type> make_manager(std::span<int const> devices,
                                           std::span<int const> helper_cpus = {})
{
  std::vector<cucascade::memory::memory_space_config> configs;
  for (auto const device : devices) {
    cucascade::memory::gpu_memory_space_config config;
    config.device_id       = device;
    config.memory_capacity = 16ULL << 20;
    configs.emplace_back(config);
  }
  return std::make_unique<manager_type>(configs, helper_cpus);
}

/// The visible GPUs grouped by island, found with a manager over all of them that is gone again
/// when this returns.
std::vector<std::vector<int>> visible_islands()
{
  int count = 0;
  REQUIRE(cudaGetDeviceCount(&count) == cudaSuccess);
  std::vector<int> devices(static_cast<std::size_t>(count));
  for (int device = 0; device < count; ++device) {
    devices[static_cast<std::size_t>(device)] = device;
  }
  auto const probe = make_manager(devices);
  auto const ids   = sirius::memory::peer_islands(probe->get_memory_spaces_for_tier(Tier::GPU));
  std::vector<std::vector<int>> islands;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    if (ids[index] >= islands.size()) { islands.resize(ids[index] + std::size_t{1}); }
    islands[ids[index]].push_back(
      probe->get_memory_spaces_for_tier(Tier::GPU)[index]->get_device_id());
  }
  return islands;
}

/// Requires that building a manager over @p devices starts no helper thread.
void require_no_helper_thread(std::span<int const> devices)
{
  auto const before = settled_helper_threads();
  auto const cpus   = cpus_of();
  {
    auto const manager = make_manager(devices);
    for (auto const* space : manager->get_memory_spaces_for_tier(Tier::GPU)) {
      CHECK(manager_type::host_or_workers_of(*space) == nullptr);
    }
    // Long enough for a helper started by mistake to name itself.
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    CHECK(helper_threads() == before);
    CHECK(cpus_of() == cpus);
  }
  CHECK(helper_threads_once(before.size()) == before);
}
}  // namespace

TEST_CASE("a memory manager over one GPU starts no host OR helper thread",
          "[host_or][host_or_ownership]")
{
  int count = 0;
  REQUIRE(cudaGetDeviceCount(&count) == cudaSuccess);
  REQUIRE(count > 0);
  // The last GPU as well as the first: the decision does not depend on which GPU it is.
  for (auto const device : {0, count - 1}) {
    CAPTURE(device);
    require_no_helper_thread(std::vector{device});
  }
}

TEST_CASE("a memory manager over GPUs that all reach each other starts no host OR helper thread",
          "[host_or][host_or_ownership][multi_gpu]")
{
  auto const islands = visible_islands();
  auto const island =
    std::ranges::find_if(islands, [](auto const& members) { return members.size() >= 2; });
  if (island == islands.end()) {
    WARN("no two visible GPUs reach each other's pools; skipping");
    return;
  }
  CAPTURE(*island);
  require_no_helper_thread(*island);
}

TEST_CASE(
  "a memory manager over GPUs in several islands owns the host OR helper threads of all "
  "its GPU spaces",
  "[host_or][host_or_ownership][multi_gpu]")
{
  auto const islands = visible_islands();
  if (islands.size() < 2) {
    WARN("every visible GPU reaches every other, or there is one GPU; skipping");
    return;
  }
  // At most twelve of the calling thread's CPUs: enough for more than one thread per OR.
  auto const all_cpus = cpus_of();
  if (host_or_workers::thread_budget(all_cpus.size()) < 2) {
    WARN("too few CPUs for a host OR helper thread; skipping");
    return;
  }
  auto const helper_cpus = std::span{all_cpus}.first(std::min<std::size_t>(12, all_cpus.size()));
  auto const budget      = host_or_workers::thread_budget(helper_cpus.size());
  REQUIRE(budget >= 2);
  // One GPU of each island.
  std::vector<int> devices;
  for (auto const& members : islands) {
    devices.push_back(members.front());
  }
  CAPTURE(devices, helper_cpus.size());
  auto const before = settled_helper_threads();
  auto manager      = make_manager(devices, helper_cpus);
  // Copied: the addresses are looked up again after the manager is gone.
  auto const listed = manager->get_memory_spaces_for_tier(Tier::GPU);
  std::vector<cucascade::memory::memory_space const*> const spaces{listed.begin(), listed.end()};
  REQUIRE(spaces.size() == devices.size());
  auto* const workers = manager_type::host_or_workers_of(*spaces.front());
  REQUIRE(workers != nullptr);
  for (auto const* space : spaces) {
    CHECK(manager_type::host_or_workers_of(*space) == workers);
  }
  CHECK(workers->max_parts() == budget);
  auto const running = helper_threads_once(before.size() + budget - 1);
  CHECK(running.size() == before.size() + budget - 1);
  // The helpers run on the given CPUs only, and starting them left this thread where it was.
  for (auto const thread : running) {
    if (std::ranges::binary_search(before, thread)) { continue; }
    CHECK(std::ranges::includes(helper_cpus, cpus_of(thread)));
  }
  CHECK(cpus_of() == all_cpus);
  manager.reset();
  for (auto const* space : spaces) {
    CHECK(manager_type::host_or_workers_of(*space) == nullptr);
  }
  CHECK(helper_threads_once(before.size()) == before);
}
