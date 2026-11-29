#!/usr/bin/env python3
"""apply_mut.py <worktree>: insert env-selected mutations (REVIEW_MUT) into the transfer head. Every replacement asserts its text occurs exactly once."""
import sys, pathlib, shutil
w = pathlib.Path(sys.argv[1]); here = pathlib.Path(__file__).parent
shutil.copy(here / "review_mut.hpp", w / "src" / "review_mut.hpp")
def patch(rel, pairs, include_after):
    f = w / rel; s = f.read_text()
    for old, new in pairs:
        assert s.count(old) == 1, (rel, old, s.count(old))
        s = s.replace(old, new)
    assert s.count(include_after) == 1, (rel, include_after)
    s = s.replace(include_after, include_after + '\n#include "review_mut.hpp"')
    f.write_text(s)
patch("src/cuda/union_transfer.cu", [
    ("        plan             = plan.split(index);\n        _report.degraded = true;",
     "        plan             = plan.split(index);\n        _report.degraded = !review::mut(\"nodeg_split\");"),
    ("      _report.degraded          = _report.degraded || _window != wanted;",
     "      _report.degraded          = _report.degraded || (_window != wanted && !review::mut(\"nodeg_window\"));"),
    ("    _report.window_chunks = static_cast<std::uint8_t>(_window);\n    return true;",
     "    _report.window_chunks = static_cast<std::uint8_t>(_window);\n    if (review::mut(\"alldeg\")) { _report.degraded = true; }\n    return true;"),
    ("      submit_merge(sequence);\n      if (_crosses_host) {\n        submit_download(sequence);",
     "      submit_merge(sequence);\n      if (_crosses_host && !review::mut(\"nocross1\")) {\n        submit_download(sequence);"),
    ("      for (auto const member : entry.others) {\n        rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device_of(member)}};\n        if (settled != nullptr) {",
     "      for (auto const member : entry.others) {\n        if (review::mut(\"nofan\") && &entry != &_islands.front()) { continue; }\n        if (review::mut(\"nofan_last\") && member == entry.others.back() && sequence + 1 == _chunks.size()) { continue; }\n        rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device_of(member)}};\n        if (settled != nullptr) {"),
], '#include "memory/host_or.hpp"')
patch("src/cuda/sirius_dynamic_bloom_filter.cu", [
    ("  state->islands = sirius::memory::peer_islands(spaces);\n",
     "  state->islands = sirius::memory::peer_islands(spaces);\n  if (review::mut(\"sep\")) { for (std::size_t i = 0; i < state->islands.size(); ++i) { state->islands[i] = static_cast<std::uint8_t>(i); } }\n"),
    ("    state->islands.assign(islands.begin(), islands.end());",
     "    if (!review::mut(\"ignore_islands\")) { state->islands.assign(islands.begin(), islands.end()); }"),
    ("  return publication{{_impl->filters}, united->host_inputs != 0, united->degraded};",
     "  return publication{{_impl->filters},\n                     review::mut(\"b_cross_always\") || (united->host_inputs != 0 && !review::mut(\"b_nocross\")),\n                     united->degraded && !review::mut(\"b_nodeg\")};"),
    ("                   _impl->host_or_workers);", "                   review::mut(\"b_noworkers\") ? nullptr : _impl->host_or_workers);"),
], '#include "memory/peer_islands.hpp"')
patch("src/op/dynamic_filter/detail/union_plan.cpp", [
    ("      if (island_ids[member] == id && contributed[member]) {",
     "      if (island_ids[member] == id && contributed[member] && !review::mut(\"plan_leader\")) {"),
    ("      if (island_ids[member] != id || member == leader) { continue; }",
     "      if ((review::mut(\"plan_group\") ? (island_ids[member] | 1) != (id | 1) : island_ids[member] != id) || member == leader) { continue; }"),
], '#include "op/dynamic_filter/detail/union_plan.hpp"')
patch("src/op/dynamic_filter/dynamic_filter_publisher.cpp", [
    ("      bool const host_staged = published_filters->crossed_host;",
     "      bool const host_staged = published_filters->crossed_host && !review::mut(\"pub_nohost\");"),
    ("      outcome.accumulation_publications_degraded = published && published_filters->degraded ? 1 : 0;",
     "      outcome.accumulation_publications_degraded = published && published_filters->degraded && !review::mut(\"pub_nodeg\") ? 1 : 0;"),
], '#include "op/dynamic_filter/dynamic_filter_publisher.hpp"')
print("mutations applied")
