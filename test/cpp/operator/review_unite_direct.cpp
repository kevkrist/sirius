// REVIEW PROBE (not for merge): R1-R4, direct `unite` calls.
#include "review_unite_common.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace {
using review::acc::fixture;
using sirius::op::detail::union_shape;
constexpr std::size_t kib = 1024;

bool lacks(std::size_t devices)
{
  if (static_cast<std::size_t>(review::acc::visible_gpus()) >= devices) { return false; }
  WARN("needs " << devices << " GPUs; skipping");
  return true;
}

/// Empty arrays first, in the middle and last; one-chunk arrays; 37 chunks of one 16-byte word;
/// short tails; a slot spanning several pinned blocks (`big_chunk`).
std::vector<union_shape> mixed_shapes(std::size_t big_chunk)
{
  return {{0, 16},
          {16, 16},
          {16 * 37, 16},
          {4096 + 16, 4096},
          {0, 1024 * kib},
          {1024 * kib, 256 * kib},
          {48, 1024 * kib},
          {2 * big_chunk + 48, big_chunk},
          {0, 16}};
}
}  // namespace

TEST_CASE("R1 direct unite is exact for mixed shapes, every refinement, mask and root",
          "[review_xfer][r1][multi_gpu]")
{
  auto const devices = GENERATE(std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{4});
  if (lacks(devices)) { return; }
  fixture fx({.devices = devices});
  auto const real  = review::real_islands(fx);
  auto const block = fx.spaces[0]
                       .get_host_staging_space()
                       .get_memory_resource_of<cucascade::memory::Tier::HOST>()
                       ->get_block_size();
  WARN("devices " << devices << " real islands " << review::describe(real) << " host block "
                  << block);
  // 2.5 pinned blocks per slot, a multiple of 16.
  auto const big = std::min<std::size_t>(block * 5 / 2 / 16 * 16, 3 * 1024 * kib);
  review::scenario data{fx, mixed_shapes(big), 0x5eed + devices};
  sirius::memory::host_or_workers workers{4};
  sirius::memory::inline_host_or_executor inline_or;
  std::size_t runs = 0;
  std::size_t bad  = 0;
  for (auto const& islands : review::refinements(real)) {
    for (std::size_t root = 0; root < devices; ++root) {
      for (unsigned mask = 0; mask < (1U << devices); ++mask) {
        auto const host_before = data.host(root)->get_total_allocated_bytes();
        auto const baseline    = fx.allocated_bytes();
        data.reset(mask, (runs % 3) * 700);
        auto const report =
          runs % 2 == 0 ? data.run(islands, mask, root, workers) : data.run(islands, mask, root, inline_or);
        ++runs;
        INFO("islands " << review::describe(islands) << " root " << root << " mask " << mask);
        REQUIRE(report);
        CHECK_FALSE(report->degraded);
        CHECK(data.streams_idle());
        CHECK(data.host(root)->get_total_allocated_bytes() == host_before);
        CHECK(fx.allocated_bytes() == baseline);
        auto const wrong = data.mismatches(data.expected(mask));
        CHECK(wrong == 0);
        bad += wrong != 0;
      }
    }
  }
  WARN("R1 devices " << devices << ": " << runs << " unite calls, " << bad << " inexact");
}

TEST_CASE("R2 unite with one chunk, no chunk, and one word", "[review_xfer][r2][multi_gpu]")
{
  if (lacks(2)) { return; }
  auto const devices = std::min<std::size_t>(4, static_cast<std::size_t>(review::acc::visible_gpus()));
  fixture fx({.devices = devices});
  auto const real = review::real_islands(fx);
  sirius::memory::host_or_workers workers{8};
  auto const shapes = GENERATE(std::vector<union_shape>{},
                               std::vector<union_shape>{{0, 16}},
                               std::vector<union_shape>{{16, 16}},
                               std::vector<union_shape>{{16, 1024 * kib}},
                               std::vector<union_shape>{{32, 16}},
                               std::vector<union_shape>{{48, 16}},
                               std::vector<union_shape>{{0, 16}, {16, 32}, {0, 16}},
                               // Chunk and array not multiples of 64: host OR parts cut at 64.
                               std::vector<union_shape>{{1024 * kib + 16, 512 * kib + 16}},
                               std::vector<union_shape>{{2048 * kib - 16, 300 * kib + 48}});
  review::scenario data{fx, shapes, 77};
  for (auto const& islands : review::refinements(real)) {
    for (std::size_t root = 0; root < devices; ++root) {
      for (unsigned mask = 0; mask < (1U << devices); ++mask) {
        data.reset(mask, 300);
        INFO("shapes " << shapes.size() << " islands " << review::describe(islands) << " root "
                       << root << " mask " << mask);
        auto const report = data.run(islands, mask, root, workers);
        REQUIRE(report);
        CHECK(data.streams_idle());
        CHECK(data.mismatches(data.expected(mask)) == 0);
      }
    }
  }
}

TEST_CASE("R3 unite stays exact when scratch and pinned memory are refused together",
          "[review_xfer][r3][multi_gpu]")
{
  if (lacks(4)) { return; }
  fixture fx({.devices = 4});
  auto const real = review::real_islands(fx);
  if (real != std::vector<std::uint8_t>{0, 0, 1, 1}) {
    WARN("needs islands {0,1},{2,3}; skipping");
    return;
  }
  // 0: nothing refused; bit 0: root scratch; bit 1: other leader's lease; bit 2: window of one.
  auto const refuse = GENERATE(range(0, 8));
  auto const root   = GENERATE(std::size_t{0}, std::size_t{3});
  review::scenario data{fx, mixed_shapes(1536 * kib), 4242};
  sirius::memory::host_or_workers workers{4};
  auto* host       = data.host(root);
  auto const block = host->get_block_size();
  auto const slot  = (1536 * kib + block - 1) / block * block;
  for (unsigned mask : {0b1111U, 0b0101U, 0b1010U, 0b0110U, 0b0001U, 0b1000U, 0b1100U, 0b0011U}) {
    INFO("refuse " << refuse << " root " << root << " mask " << mask);
    data.reset(mask, 500);
    auto const baseline = fx.allocated_bytes();
    auto const stream   = fx.publication_stream(static_cast<int>(root));
    rmm::cuda_set_device_raii root_guard{rmm::cuda_device_id{static_cast<int>(root)}};
    auto refusing = (refuse & 1) ? sirius::op::detail::scoped_replica_reservation::try_acquire(
                                     fx.gpu(static_cast<int>(root)), 256, stream)
                                 : std::optional<sirius::op::detail::scoped_replica_reservation>{};
    std::optional<rmm::device_async_resource_ref> scratch;
    if (refuse & 1) {
      REQUIRE(refusing);
      scratch = refusing->allocator();
    }
    std::optional<sirius::op::detail::union_report> report;
    {
      // The leader of the island the root is not in: its first contributing member.
      std::vector<decltype(fx.gpu(0).make_reservation_or_null(0))> hogs;
      if (refuse & 2) {
        for (int device : (root == 0 ? std::array{2, 3} : std::array{0, 1})) {
          hogs.push_back(fx.gpu(device).make_reservation_or_null(fx.reservable(device)));
          REQUIRE(hogs.back());
        }
      }
      // Leave room for exactly one chunk in flight at the largest possible input count (4 + 1).
      decltype(host->reserve_upto(0)) blocker{};
      decltype(host->allocate_multiple_blocks(0)) rest{};
      if (refuse & 4) {
        blocker = host->reserve_upto(host->get_available_memory());
        REQUIRE(blocker);
        // Room for one chunk in flight of five slots, but not for two chunks of three.
        rest = host->allocate_multiple_blocks(host->get_available_memory() - 5 * slot);
      }
      auto const host_before = host->get_total_allocated_bytes();
      report                 = data.run(real, mask, root, workers, scratch);
      CHECK(host->get_total_allocated_bytes() == host_before);
    }
    refusing.reset();
    REQUIRE(report);
    UNSCOPED_INFO("islands " << int{report->islands} << " inputs " << int{report->host_inputs}
                             << " window " << int{report->window_chunks} << " degraded "
                             << report->degraded);
    CHECK(data.streams_idle());
    CHECK(fx.allocated_bytes() == baseline);
    CHECK(data.mismatches(data.expected(mask)) == 0);
  }
}

TEST_CASE("R4 concurrent direct unites with different roots share workers and stay exact",
          "[review_xfer][r4][multi_gpu]")
{
  if (lacks(4)) { return; }
  fixture fx({.devices = 4});
  auto const real = review::real_islands(fx);
  auto const all  = review::refinements(real);
  // Each thread needs streams of its own: one fixture per thread shares the GPUs only.
  constexpr std::size_t threads = 6;
  auto const workers            = sirius::memory::host_or_workers::shared();
  std::vector<std::string> failures(threads);
  {
    std::vector<std::jthread> pool;
    for (std::size_t index = 0; index < threads; ++index) {
      pool.emplace_back([&, index] {
        try {
          // Own streams and arrays; the fixture's spaces are shared.
          std::vector<std::unique_ptr<rmm::cuda_stream>> streams;
          std::vector<std::vector<std::unique_ptr<rmm::device_buffer>>> arrays(4);
          std::vector<std::vector<std::byte*>> pointers(4);
          std::vector<std::vector<std::byte>> original(4);
          std::vector<union_shape> const shapes{{3 * 512 * kib + 32, 512 * kib}};
          std::mt19937_64 random{index};
          std::vector<std::byte> want(shapes[0].bytes);
          for (int device = 0; device < 4; ++device) {
            rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
            streams.push_back(
              std::make_unique<rmm::cuda_stream>(rmm::cuda_stream::flags::non_blocking));
            arrays[device].push_back(std::make_unique<rmm::device_buffer>(
              shapes[0].bytes, streams.back()->view(), fx.gpu(device).get_default_allocator()));
            pointers[device].push_back(static_cast<std::byte*>(arrays[device][0]->data()));
            original[device].resize(shapes[0].bytes);
            for (std::size_t at = 0; at + 8 <= shapes[0].bytes; at += 8) {
              auto const word = random() & random() & random();
              std::memcpy(original[device].data() + at, &word, 8);
            }
          }
          auto const root = static_cast<int>(index % 4);
          rmm::cuda_set_device_raii root_guard{rmm::cuda_device_id{root}};
          rmm::cuda_stream publication{rmm::cuda_stream::flags::non_blocking};
          for (std::size_t round = 0; round < 40; ++round) {
            std::ranges::fill(want, std::byte{0});
            for (int device = 0; device < 4; ++device) {
              rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
              if (cudaMemcpy(pointers[device][0],
                             original[device].data(),
                             shapes[0].bytes,
                             cudaMemcpyHostToDevice) != cudaSuccess) {
                throw std::runtime_error{"fill"};
              }
              for (std::size_t at = 0; at < want.size(); ++at) {
                want[at] |= original[device][at];
              }
            }
            std::vector<sirius::op::detail::union_member> members;
            for (int device = 0; device < 4; ++device) {
              members.push_back({&fx.gpu(device),
                                 ::cuda::stream_ref{streams[device]->value()},
                                 std::span<std::byte* const>{pointers[device]},
                                 true});
            }
            auto const& islands = all[(index + round) % all.size()];
            auto const report   = sirius::op::detail::unite(
              {members,
               islands,
               shapes,
               static_cast<std::size_t>(root),
               ::cuda::stream_ref{publication.value()},
               fx.gpu(root).get_default_allocator(),
               fx.spaces[root]
                 .get_host_staging_space()
                 .get_memory_resource_of<cucascade::memory::Tier::HOST>()},
              sirius::op::detail::union_or_runner::of(*workers));
            if (!report) { throw std::runtime_error{"refused"}; }
            for (int device = 0; device < 4; ++device) {
              rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
              std::vector<std::byte> got(want.size());
              if (cudaMemcpy(got.data(), pointers[device][0], got.size(), cudaMemcpyDeviceToHost) !=
                  cudaSuccess) {
                throw std::runtime_error{"read"};
              }
              if (got != want) {
                throw std::runtime_error{"inexact union, round " + std::to_string(round) +
                                         " device " + std::to_string(device) + " islands " +
                                         review::describe(islands)};
              }
            }
          }
          for (int device = 0; device < 4; ++device) {
            rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
            arrays[device].clear();
            streams[device].reset();
          }
        } catch (std::exception const& error) {
          failures[index] = error.what();
        }
      });
    }
  }
  for (auto const& failure : failures) {
    CHECK(failure.empty());
    if (!failure.empty()) { WARN(failure); }
  }
}
