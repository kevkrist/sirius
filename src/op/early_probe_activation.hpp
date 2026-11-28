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
 * @file early_probe_activation.hpp
 * @brief Early Probe Activation of a build-first hash join: the decision and its Memory Admission
 *
 * A BUILD_PROBE `sirius_physical_hash_join` normally names its probe producer only once its build
 * data is deposited (Ordinary Probe Activation). Early Probe Activation names the probe producer
 * once, earlier: after Build Layout Completion, when the join's own Publication Session is
 * Terminal, the Channel of every Started Consumer is Terminal, and Memory Admission holds. Probe
 * batches then wait in the ordinary repositories; hash probing still waits for each partition's
 * built hash table.
 *
 * This file holds the pure decisions: `decide_activation`, and `admits_build_progress` with
 * `charge_build_batch` for the Memory Admission.
 */

#pragma once

#include "memory/size_arithmetic.hpp"
#include "op/early_probe_mode.hpp"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>

namespace sirius::op {

/**
 * @brief Why a join was, or was not yet, activated early
 */
enum class activation_verdict : std::uint8_t {
  open,                  ///< Every condition holds
  ineligible,            ///< The join can never be activated early
  build_layout_pending,  ///< The build PARTITION pipeline has not finished
  session_pending,       ///< The join's own Publication Session is not Terminal
  channels_pending,      ///< A Started Consumer's Channel is not Terminal
  memory_refused         ///< Memory Admission could not be shown
};

/**
 * @brief The spelling of @p verdict in the `[early_probe]` log line
 */
[[nodiscard]] constexpr std::string_view to_string(activation_verdict verdict) noexcept
{
  switch (verdict) {
    case activation_verdict::open: return "open";
    case activation_verdict::ineligible: return "ineligible";
    case activation_verdict::build_layout_pending: return "build_layout_pending";
    case activation_verdict::session_pending: return "session_pending";
    case activation_verdict::channels_pending: return "channels_pending";
    case activation_verdict::memory_refused: return "memory_refused";
  }
  return "invalid";
}

/**
 * @brief The facts `decide_activation` judges
 */
struct activation_inputs {
  /** @brief Decided when the join is bound */
  bool eligible = false;
  /** @brief The build PARTITION pipeline has finished */
  bool build_layout_complete = false;
  /** @brief The join's own Publication Session is Terminal */
  bool session_terminal = false;
  /** @brief Started Consumers whose Channel is not Terminal and whose pipeline has not finished */
  std::size_t pending_channels = 0;
  /** @brief `admits_build_progress` holds for the join's remaining build */
  bool memory_admitted = false;
};

/**
 * @brief Decides Early Probe Activation from @p inputs
 *
 * @return `open` when every condition holds; otherwise the first failing condition in the order
 * eligibility, Build Layout Completion, own session, Channels, Memory Admission
 */
[[nodiscard]] constexpr activation_verdict decide_activation(
  activation_inputs const& inputs) noexcept
{
  if (!inputs.eligible) { return activation_verdict::ineligible; }
  if (!inputs.build_layout_complete) { return activation_verdict::build_layout_pending; }
  if (!inputs.session_terminal) { return activation_verdict::session_pending; }
  if (inputs.pending_channels != 0) { return activation_verdict::channels_pending; }
  if (!inputs.memory_admitted) { return activation_verdict::memory_refused; }
  return activation_verdict::open;
}

/**
 * @brief One GPU's memory as the Memory Admission of Early Probe Activation reads it
 */
struct gpu_headroom {
  std::size_t used_bytes           = 0;  ///< Live reservations plus resident data
  std::size_t stop_threshold_bytes = 0;  ///< Usage at which spilling stops (lower hysteresis edge)
};

/**
 * @brief Whether every GPU stays at or below its spill-stop threshold after the build has finished
 *
 * This is the Memory Admission of Early Probe Activation. Setting the Build-Progress Demand aside
 * first leaves the whole band between the spill-stop and spill-start thresholds free for early
 * probe output before ordinary backpressure begins.
 *
 * @param headroom One `gpu_headroom` per GPU of the query
 * @param demand_bytes The Build-Progress Demand of each GPU, in the order of @p headroom
 * @return true iff `used + demand <= stop` on every GPU and no demand is left without a GPU
 */
template <std::ranges::input_range Headroom, std::ranges::input_range Demand>
  requires std::convertible_to<std::ranges::range_reference_t<Headroom>, gpu_headroom const&> &&
           std::convertible_to<std::ranges::range_reference_t<Demand>, std::size_t>
[[nodiscard]] constexpr bool admits_build_progress(Headroom&& headroom,
                                                   Demand&& demand_bytes) noexcept
{
  auto demand           = std::ranges::begin(demand_bytes);
  auto const demand_end = std::ranges::end(demand_bytes);
  for (gpu_headroom const& gpu : headroom) {
    std::size_t needed = 0;
    if (demand != demand_end) {
      needed = *demand;
      ++demand;
    }
    if (gpu.used_bytes > gpu.stop_threshold_bytes ||
        needed > gpu.stop_threshold_bytes - gpu.used_bytes) {
      return false;
    }
  }
  return demand == demand_end;
}

/**
 * @brief Copies of a build batch its GPU still has to hold while the batch waits for its CONCAT:
 * the concatenated output, and the hash table with its working set
 */
inline constexpr std::size_t pending_build_copies = 2;

/**
 * @brief Copies of a build batch its GPU still has to hold once its CONCAT has deposited it: the
 * hash table with its working set
 */
inline constexpr std::size_t deposited_build_copies = 1;

/**
 * @brief Adds one build batch's share of the Build-Progress Demand
 *
 * The batch is charged to the GPU its partition is placed on: its bytes once more if it is not
 * resident there yet, plus @p copies times its bytes. A batch of an unpinned partition, or of a
 * partition placed on a GPU outside @p gpu_ids, may be built anywhere and is charged to every GPU.
 *
 * @param[in,out] demand_bytes Demand per GPU, in the order of @p gpu_ids; sums saturate
 * @param gpu_ids The device IDs of the query's GPUs
 * @param placed_on The GPU the batch's partition is placed on, or nullopt when unpinned
 * @param resident_on The GPU the batch currently resides on, or nullopt when on no GPU
 * @param batch_bytes The batch's uncompressed size
 * @param copies `pending_build_copies` or `deposited_build_copies`
 */
constexpr void charge_build_batch(std::span<std::size_t> demand_bytes,
                                  std::span<int const> gpu_ids,
                                  std::optional<int> placed_on,
                                  std::optional<int> resident_on,
                                  std::size_t batch_bytes,
                                  std::size_t copies) noexcept
{
  auto const pinned = placed_on && std::ranges::find(gpu_ids, *placed_on) != gpu_ids.end();
  auto const count  = std::min(demand_bytes.size(), gpu_ids.size());
  for (std::size_t index = 0; index < count; ++index) {
    if (pinned && *placed_on != gpu_ids[index]) { continue; }
    auto const landing = resident_on == gpu_ids[index] ? std::size_t{0} : batch_bytes;
    auto const needed =
      memory::saturating_add(landing, memory::saturating_mul(copies, batch_bytes));
    demand_bytes[index] = memory::saturating_add(demand_bytes[index], needed);
  }
}

}  // namespace sirius::op
