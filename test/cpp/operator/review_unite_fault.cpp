// REVIEW PROBE (not for merge): R5 exhaustive one-shot CUDA fault sweep and R6 delay sweep over
// every interceptable call of a `unite`, on the real islands, on single-member islands, and with a
// single contributor (pass-through).
#include "review_unite_common.hpp"
#include "utils/cuda_status_fault.hpp"

#include <cstdio>
#include <exception>

namespace {
using fault = sirius::test::scoped_cuda_status_fault;
using review::acc::fixture;
constexpr std::size_t kib = 1024;

struct plan_case {
  char const* name;
  bool singletons;
  unsigned mask;
  std::size_t root;
};

std::vector<plan_case> cases()
{
  return {{"real islands, all contribute, root 0", false, 0b1111, 0},
          {"real islands, all contribute, root 3", false, 0b1111, 3},
          {"singletons, all contribute", true, 0b1111, 1},
          {"real islands, one island contributes (pass-through)", false, 0b0011, 0},
          {"real islands, far island contributes (pass-through)", false, 0b1100, 0},
          {"singletons, one contributor (pass-through)", true, 0b0100, 0}};
}

char const* name_of(fault::operation operation)
{
  switch (operation) {
    case fault::wait_event: return "wait_event";
    case fault::copy_peer: return "copy_peer";
    case fault::enqueue_copy_batch: return "enqueue_copy_batch";
    case fault::record_event: return "record_event";
    case fault::create_event: return "create_event";
    case fault::synchronize_event: return "synchronize_event";
    case fault::synchronize_stream: return "synchronize_stream";
    case fault::synchronize_stream_unjoined: return "synchronize_stream_unjoined";
    case fault::acquire_stream: return "acquire_stream";
    default: return "?";
  }
}
}  // namespace

TEST_CASE("R5 a CUDA failure at any call of a unite is joined, cleaned up and recoverable",
          "[review_xfer][r5][multi_gpu][cuda_status_fault]")
{
  if (review::acc::visible_gpus() < 4) {
    WARN("needs 4 GPUs; skipping");
    return;
  }
  fixture fx({.devices = 4});
  auto const real = review::real_islands(fx);
  std::vector<std::uint8_t> const separate{0, 1, 2, 3};
  // Two arrays of three chunks, the last short: both scratch buffers and window slots are reused.
  review::scenario data{fx, {{2 * 256 * kib + 32, 256 * kib}, {2 * 256 * kib + 32, 256 * kib}}, 9};
  sirius::memory::host_or_workers workers{4};
  auto const operation = GENERATE(fault::copy_peer,
                                  fault::wait_event,
                                  fault::record_event,
                                  fault::enqueue_copy_batch,
                                  fault::synchronize_event,
                                  fault::synchronize_stream,
                                  fault::synchronize_stream_unjoined,
                                  fault::create_event,
                                  fault::acquire_stream);
  for (auto const& entry : cases()) {
    auto const& islands = entry.singletons ? separate : real;
    auto const want     = data.expected(entry.mask);
    auto* host          = data.host(entry.root);
    std::size_t fired = 0, threw = 0, leaked = 0, busy = 0, unjoined = 0, inexact = 0,
                unrecovered = 0, silent = 0, other_type = 0;
    std::size_t skip = 0;
    std::size_t skip_limit = 2000;
    for (; skip < skip_limit; ++skip) {
      data.reset(entry.mask, 0);
      auto const baseline    = fx.allocated_bytes();
      auto const host_before = host->get_total_allocated_bytes();
      bool consumed          = false;
      bool thrown            = false;
      bool joined            = true;
      bool invalid           = false;
      std::optional<sirius::op::detail::union_report> report;
      {
        fault injection{operation, cudaErrorInvalidValue, skip};
        try {
          report = data.run(islands, entry.mask, entry.root, workers);
        } catch (sirius::op::detail::accumulation_cuda_error const&) {
          thrown = true;
        } catch (std::exception const& error) {
          thrown = true;
          ++other_type;
          if (other_type == 1) { WARN(name_of(operation) << " skip " << skip << " threw " << error.what()); }
        }
        consumed = injection.consumed();
        joined   = injection.all_submitted_streams_joined();
        invalid  = injection.invalid_join();
      }
      if (!consumed) {
        // The call sequence is shorter than `skip`: an ordinary run, which must be exact.
        if (thrown || !report || data.mismatches(want) != 0) { ++inexact; }
        break;
      }
      ++fired;
      if (operation == fault::acquire_stream) { skip_limit = skip + 1; }
      threw += thrown;
      silent += !thrown;
      unjoined += !joined || invalid;
      busy += !data.streams_idle();
      leaked += fx.allocated_bytes() != baseline || host->get_total_allocated_bytes() != host_before;
      if (!thrown) {
        // A swallowed failure must still leave the exact union.
        if (!report || data.mismatches(want) != 0) { ++inexact; }
        continue;
      }
      // Whatever the failed call left behind, a second call must complete the union.
      try {
        auto const again = data.run(islands, entry.mask, entry.root, workers);
        if (!again || data.mismatches(want) != 0) { ++unrecovered; }
      } catch (std::exception const&) {
        ++unrecovered;
      }
    }
    std::printf("R5 %-28s | %-52s | calls %4zu fired %4zu threw %4zu silent %zu other-type %zu | "
                "unjoined %zu busy %zu leaked %zu inexact %zu unrecovered %zu\n",
                name_of(operation), entry.name, skip, fired, threw, silent, other_type, unjoined,
                busy, leaked, inexact, unrecovered);
    std::fflush(stdout);
    CHECK(unjoined == 0);
    CHECK(busy == 0);
    CHECK(leaked == 0);
    CHECK(inexact == 0);
    CHECK(unrecovered == 0);
    CHECK(skip < 2000);
  }
}

TEST_CASE("R6 delaying any single submitted call of a unite never changes the union",
          "[review_xfer][r6][multi_gpu][cuda_status_fault]")
{
  if (review::acc::visible_gpus() < 4) {
    WARN("needs 4 GPUs; skipping");
    return;
  }
  fixture fx({.devices = 4});
  auto const real = review::real_islands(fx);
  std::vector<std::uint8_t> const separate{0, 1, 2, 3};
  review::scenario data{fx, {{4 * 256 * kib + 32, 256 * kib}, {16 * 5, 16}}, 11};
  sirius::memory::host_or_workers workers{4};
  auto const operation =
    GENERATE(fault::copy_peer, fault::wait_event, fault::record_event, fault::enqueue_copy_batch);
  for (auto const& entry : cases()) {
    auto const& islands = entry.singletons ? separate : real;
    auto const want     = data.expected(entry.mask);
    std::size_t inexact = 0;
    std::size_t skip    = 0;
    for (; skip < 2000; ++skip) {
      data.reset(entry.mask, 0);
      bool consumed = false;
      std::optional<sirius::op::detail::union_report> report;
      {
        fault injection{operation, cudaSuccess, skip, nullptr, std::chrono::milliseconds{4}};
        report   = data.run(islands, entry.mask, entry.root, workers);
        consumed = injection.consumed();
      }
      if (!report || data.mismatches(want) != 0 || !data.streams_idle()) {
        ++inexact;
        WARN("R6 " << name_of(operation) << " " << entry.name << " inexact at delayed call " << skip);
      }
      if (!consumed) { break; }
    }
    std::printf("R6 %-20s | %-52s | delayed calls %4zu inexact %zu\n", name_of(operation),
                entry.name, skip, inexact);
    std::fflush(stdout);
    CHECK(inexact == 0);
  }
}
