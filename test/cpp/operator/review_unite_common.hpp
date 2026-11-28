// REVIEW PROBE (not for merge): direct `unite` scenarios with dense random data, heterogeneous
// shapes, and content that is only established by work still pending on each member's stream.
#pragma once

#include "dynamic_filter_accumulation_test_utils.hpp"
#include "memory/host_or.hpp"
#include "memory/peer_islands.hpp"
#include "op/dynamic_filter/detail/union_transfer.hpp"
#include "op/dynamic_filter/dynamic_filter_replica_reservation.hpp"

#include <rmm/cuda_device.hpp>
#include <rmm/cuda_stream.hpp>
#include <rmm/device_buffer.hpp>

#include <catch.hpp>
#include <cucascade/memory/fixed_size_host_memory_resource.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace review {
namespace acc = sirius::test::accumulation;
namespace op  = sirius::op;

inline void nap(void* micros)
{
  std::this_thread::sleep_for(std::chrono::microseconds{reinterpret_cast<std::uintptr_t>(micros)});
}

/// Arrays of `shapes` on every GPU of a fixture; sparse random content staged on each GPU.
struct scenario {
  acc::fixture& fixture;
  std::vector<op::detail::union_shape> shapes;
  std::size_t devices;
  // [member][array]
  std::vector<std::vector<std::unique_ptr<rmm::device_buffer>>> staged;
  std::vector<std::vector<std::unique_ptr<rmm::device_buffer>>> arrays;
  std::vector<std::vector<std::byte*>> pointers;
  std::vector<std::vector<std::vector<std::byte>>> original;

  scenario(acc::fixture& fixture_, std::vector<op::detail::union_shape> shapes_, std::uint64_t seed)
    : fixture{fixture_}, shapes{std::move(shapes_)}, devices{fixture_.spaces.size()}
  {
    std::mt19937_64 random{seed};
    staged.resize(devices);
    arrays.resize(devices);
    pointers.resize(devices);
    original.resize(devices);
    for (std::size_t member = 0; member < devices; ++member) {
      auto const device = static_cast<int>(member);
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
      auto const mr     = fixture.gpu(device).get_default_allocator();
      auto const stream = fixture.task_stream(device);
      for (auto const& shape : shapes) {
        std::vector<std::byte> bytes(shape.bytes);
        for (std::size_t index = 0; index + 8 <= bytes.size(); index += 8) {
          auto const word = random() & random() & random();  // 1/8 of the bits set
          std::memcpy(bytes.data() + index, &word, 8);
        }
        if (shape.bytes == 0) {
          staged[member].push_back(nullptr);
          arrays[member].push_back(nullptr);
          pointers[member].push_back(nullptr);
        } else {
          staged[member].push_back(std::make_unique<rmm::device_buffer>(shape.bytes, stream, mr));
          arrays[member].push_back(std::make_unique<rmm::device_buffer>(shape.bytes, stream, mr));
          pointers[member].push_back(static_cast<std::byte*>(arrays[member].back()->data()));
          REQUIRE(cudaMemcpy(staged[member].back()->data(),
                             bytes.data(),
                             shape.bytes,
                             cudaMemcpyHostToDevice) == cudaSuccess);
        }
        original[member].push_back(std::move(bytes));
      }
      REQUIRE(cudaStreamSynchronize(stream.get()) == cudaSuccess);
    }
  }

  ~scenario()
  {
    for (std::size_t member = 0; member < devices; ++member) {
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{static_cast<int>(member)}};
      (void)cudaStreamSynchronize(fixture.task_stream(static_cast<int>(member)).get());
      staged[member].clear();
      arrays[member].clear();
    }
  }

  /// Fills every array with garbage now, then queues on each member's stream: a nap, the zero
  /// fill, and for contributors the copy of the staged content. The right content exists only
  /// once that queued work ran.
  void reset(unsigned mask, std::uintptr_t nap_micros)
  {
    for (std::size_t member = 0; member < devices; ++member) {
      auto const device = static_cast<int>(member);
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
      auto const stream = fixture.task_stream(device).get();
      REQUIRE(cudaStreamSynchronize(stream) == cudaSuccess);
      for (std::size_t array = 0; array < shapes.size(); ++array) {
        if (shapes[array].bytes == 0) { continue; }
        REQUIRE(cudaMemsetAsync(pointers[member][array], 0xA5, shapes[array].bytes, stream) ==
                cudaSuccess);
      }
      REQUIRE(cudaStreamSynchronize(stream) == cudaSuccess);
      if (nap_micros != 0) {
        REQUIRE(cudaLaunchHostFunc(stream, nap, reinterpret_cast<void*>(nap_micros)) ==
                cudaSuccess);
      }
      for (std::size_t array = 0; array < shapes.size(); ++array) {
        if (shapes[array].bytes == 0) { continue; }
        REQUIRE(cudaMemsetAsync(pointers[member][array], 0, shapes[array].bytes, stream) ==
                cudaSuccess);
        if ((mask >> member & 1U) != 0) {
          REQUIRE(cudaMemcpyAsync(pointers[member][array],
                                  staged[member][array]->data(),
                                  shapes[array].bytes,
                                  cudaMemcpyDeviceToDevice,
                                  stream) == cudaSuccess);
        }
      }
    }
  }

  [[nodiscard]] std::vector<std::vector<std::byte>> expected(unsigned mask) const
  {
    std::vector<std::vector<std::byte>> result;
    for (std::size_t array = 0; array < shapes.size(); ++array) {
      std::vector<std::byte> bytes(shapes[array].bytes);
      for (std::size_t member = 0; member < devices; ++member) {
        if ((mask >> member & 1U) == 0) { continue; }
        for (std::size_t index = 0; index < bytes.size(); ++index) {
          bytes[index] |= original[member][array][index];
        }
      }
      result.push_back(std::move(bytes));
    }
    return result;
  }

  [[nodiscard]] cucascade::memory::fixed_size_host_memory_resource* host(std::size_t root) const
  {
    return fixture.spaces[root]
      .get_host_staging_space()
      .get_memory_resource_of<cucascade::memory::Tier::HOST>();
  }

  /// Calls `unite` with the root's GPU current.
  template <class Executor>
  [[nodiscard]] std::optional<op::detail::union_report> run(
    std::span<std::uint8_t const> islands,
    unsigned mask,
    std::size_t root,
    Executor& executor,
    std::optional<rmm::device_async_resource_ref> root_scratch = std::nullopt)
  {
    std::vector<op::detail::union_member> members;
    for (std::size_t member = 0; member < devices; ++member) {
      auto const device = static_cast<int>(member);
      members.push_back({&fixture.gpu(device),
                         fixture.task_stream(device),
                         std::span<std::byte* const>{pointers[member]},
                         (mask >> member & 1U) != 0});
    }
    auto const device = static_cast<int>(root);
    rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
    return op::detail::unite(
      {members,
       islands,
       shapes,
       root,
       fixture.publication_stream(device),
       root_scratch ? *root_scratch : fixture.gpu(device).get_default_allocator(),
       host(root)},
      op::detail::union_or_runner::of(executor));
  }

  /// Number of (member, array) pairs whose bytes differ from `want`; reads with blocking copies
  /// that do not order after any non-blocking stream.
  [[nodiscard]] std::size_t mismatches(std::vector<std::vector<std::byte>> const& want) const
  {
    std::size_t bad = 0;
    for (std::size_t member = 0; member < devices; ++member) {
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{static_cast<int>(member)}};
      for (std::size_t array = 0; array < shapes.size(); ++array) {
        if (shapes[array].bytes == 0) { continue; }
        std::vector<std::byte> got(shapes[array].bytes);
        REQUIRE(cudaMemcpy(got.data(),
                           pointers[member][array],
                           got.size(),
                           cudaMemcpyDeviceToHost) == cudaSuccess);
        if (got != want[array]) {
          ++bad;
          auto const at = static_cast<std::size_t>(
            std::ranges::mismatch(got, want[array]).in1 - got.begin());
          UNSCOPED_INFO("member " << member << " array " << array << " first differing byte "
                                  << at << " of " << got.size() << " (chunk "
                                  << at / shapes[array].chunk_bytes << ")");
        }
      }
    }
    return bad;
  }

  [[nodiscard]] bool streams_idle() const
  {
    bool idle = true;
    for (std::size_t member = 0; member < devices; ++member) {
      auto const device = static_cast<int>(member);
      rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
      idle = idle && cudaStreamQuery(fixture.task_stream(device).get()) == cudaSuccess &&
             cudaStreamQuery(fixture.publication_stream(device).get()) == cudaSuccess;
      (void)cudaGetLastError();
    }
    return idle;
  }
};

[[nodiscard]] inline std::vector<std::uint8_t> real_islands(acc::fixture const& fixture)
{
  std::vector<cucascade::memory::memory_space const*> spaces;
  for (auto const& space : fixture.spaces) {
    spaces.push_back(&space.get_gpu_space());
  }
  return sirius::memory::peer_islands(spaces);
}

/// Every grouping that only divides the real islands (every set partition refining them).
[[nodiscard]] inline std::vector<std::vector<std::uint8_t>> refinements(
  std::vector<std::uint8_t> const& real)
{
  std::vector<std::vector<std::uint8_t>> result;
  auto const count = real.size();
  std::vector<std::uint8_t> ids(count, 0);
  // Restricted growth strings.
  auto const visit = [&](auto&& self, std::size_t position, std::uint8_t used) -> void {
    if (position == count) {
      bool legal = true;
      for (std::size_t left = 0; left < count; ++left) {
        for (std::size_t right = left + 1; right < count; ++right) {
          legal = legal && (ids[left] != ids[right] || real[left] == real[right]);
        }
      }
      if (legal) { result.push_back(ids); }
      return;
    }
    for (std::uint8_t id = 0; id <= used; ++id) {
      ids[position] = id;
      self(self, position + 1, static_cast<std::uint8_t>(std::max<int>(used, id + 1)));
    }
  };
  visit(visit, 0, 0);
  return result;
}

[[nodiscard]] inline std::string describe(std::span<std::uint8_t const> islands)
{
  std::string text;
  for (auto const island : islands) {
    text += std::to_string(island);
  }
  return text;
}
}  // namespace review
