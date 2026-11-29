#!/usr/bin/env python3
"""Rebuilds the construction stack (#2569, #2570) over the round-3 transfer PR, one tree per commit.

Usage: build_stack4.py [--xfer prod/xfer-main] [--prefix prod/stack4] [--log FILE]
  result: <prefix>-2569-on-xfer (X3 + 14 commits), <prefix>-2570-on-xfer (+ 11 commits)

X2 = prod/xfer-3-round2 (the transfer head the tested stack prod/stack3-* sits on), X3 = --xfer.
For every commit c of X2..prod/stack3-2570-on-xfer the new tree is tree(c) + (X3 - X2), per file, 3-way, plus the
named rules below. A rule asserts the text it replaces (and the number of merge conflicts it expects) and the script
stops if it does not apply exactly. Rules, in the order they run:
  1. delta rules: files X3 changed that the stack changed too, where a line merge conflicts.
  2. D2: `constructed_filters` carries `std::optional<bloom_transfer> bloom` instead of the two Bloom members, from the
     commit that adds the type; its readers in the publisher; a test of every state.
  3. format: the stack's own clang-format defects, repaired in the commit that introduced them.
Every tree is then searched for the names X3 and D2 deleted, and every C++ file that differs from X3 must be
clang-format clean. Messages, authors, committers and both dates are those of c.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

REPO = '/opt/dlami/nvme/dfperf/repo'
HERE = os.path.dirname(os.path.abspath(__file__))
CLANG_FORMAT = '/home/ubuntu/.cache/pre-commit/repooy_579pg/py_env-python3.14/bin/clang-format'  # the hook's 20.1.4
X, OLD = 'prod/xfer-3-round2', 'prod/stack3-2570-on-xfer'

UNION_TEST = 'test/cpp/operator/test_dynamic_filter_union_transfer.cpp'
ACCUMULATION_TEST = 'test/cpp/operator/test_dynamic_filter_accumulation.cpp'
CONSTRUCTION_TEST = 'test/cpp/operator/test_build_filter_construction.cpp'
CONFIG_TEST = 'test/cpp/config/test_config_create.cpp'
BUILDER_HPP = 'src/op/dynamic_filter/detail/accumulated_bloom_builder.hpp'
CONSTRUCTION_HPP = 'src/op/dynamic_filter/build_filter_construction.hpp'
CONSTRUCTION_CPP = 'src/op/dynamic_filter/build_filter_construction.cpp'
CONSTRUCTION_PLAN_HPP = 'src/op/dynamic_filter/construction_plan.hpp'
PUBLISHER = 'src/op/dynamic_filter/dynamic_filter_publisher.cpp'
JOIN_PLANNER = 'src/planner/sirius_plan_comparison_join.cpp'
DF_DOC = 'docs/super-sirius/dynamic-filters.md'
MGPU_DOC = 'docs/super-sirius/multi-gpu-architecture.md'
FIRST = 1  # "log one outcome line per join key": the planner's `hj.dynamic_filter_signature` assignment
CONSTRUCTION = 8  # "construct filters from certified batches": adds build_filter_construction.{hpp,cpp} and its test
STYLE_1 = 9  # "unify doc comments and UPPER_CASE enumerators": `///<` members, `/** @brief */` test helpers
UNIFIED = 15  # "construct at every build PARTITION": the publisher publishes constructed filters
ONE_FORM = 17  # "delete the one-shot deposit path": shared-geometry `try_create` deleted, [construction] tags
RETIRE = 18  # "retire enable_dynamic_filter_multi_partition": shortens a chained call in test_config_create.cpp
DOCS = 19  # "document unified construction"
# Names X3 and D2 deleted; no tree may keep one. `host_staged` is a legitimate name elsewhere, hence the second list.
DELETED = r'helper_cpus|bloom_crossed_host|bloom_degraded|std::optional<bool>\s+bloom'
DELETED_IN_PUBLISHER = r'\bhost_staged\b'


def git(*args, data=None, env=None, check=True):
    r = subprocess.run(('git', '-C', REPO) + args, input=data, capture_output=True, env=env)
    if check and r.returncode != 0:
        sys.exit(f'git {" ".join(args)}: {r.stderr.decode()}')
    return r


def blob(commit, path):
    r = git('rev-parse', '-q', '--verify', f'{commit}:{path}', check=False)
    return r.stdout.decode().strip() if r.returncode == 0 else None


def text(blob_id):
    return git('cat-file', 'blob', blob_id).stdout.decode() if blob_id else ''


def merge3(ours, base, theirs, favor_ours=False):
    """3-way line merge of three texts -> (merged, conflicts). With favor_ours a conflict keeps our lines."""
    with tempfile.TemporaryDirectory() as d:
        names = []
        for name, content in (('o', ours), ('b', base), ('t', theirs)):
            names.append(os.path.join(d, name))
            with open(names[-1], 'w') as f:
                f.write(content)
        r = subprocess.run(['git', 'merge-file', '-p'] + (['--ours'] if favor_ours else []) + names, capture_output=True)
        return r.stdout.decode(), r.returncode


def swap(s, old, new, what, times=1):
    if s.count(old) != times:
        sys.exit(f'rule "{what}": expected text found {s.count(old)} times, not {times}')
    return s.replace(old, new)


def ours_where_conflicting(ours, base, theirs, conflicts, what):
    """The 3-way merge with our lines in exactly `conflicts` conflicting places (the caller's rule rewrites them)."""
    _, found = merge3(ours, base, theirs)
    if found != conflicts:
        sys.exit(f'rule "{what}": {found} conflicts, expected {conflicts}')
    return merge3(ours, base, theirs, favor_ours=True)[0]


_formatted = {}


def clang_format(path, s):
    if (path, s) not in _formatted:
        r = subprocess.run([CLANG_FORMAT, '-style=file', f'--assume-filename={REPO}/{path}'], input=s.encode(),
                           capture_output=True, check=True)
        _formatted[(path, s)] = r.stdout.decode()
    return _formatted[(path, s)]


def formatted(path, s, what):
    """clang-format's output for `s`, which must be a fixed point."""
    out = clang_format(path, s)
    if clang_format(path, out) != out:
        sys.exit(f'rule "{what}": clang-format is not stable on {path}')
    return out


# ---- 1. delta rules ----------------------------------------------------------------------------------------------

def rule_builder_hpp(n, ours, base, theirs):
    """From ONE_FORM the stack's only `try_create` describes `islands` in the paragraph X3 rewords ("started any" ->
    "created any"): keep the stack's paragraph, apply the wording. Both words are 7 letters, so no line reflows."""
    if n < ONE_FORM:
        return ours_where_conflicting(ours, base, theirs, 0, 'builder header before the one form'), None
    merged = ours_where_conflicting(ours, base, theirs, 1, 'builder header')
    merged = swap(merged, 'if it started any,', 'if it created any,', 'builder paragraph wording')
    for phrase in ('started any', 'every group of GPUs'):
        if phrase in merged:
            sys.exit(f'rule "builder header": X2 wording left: {phrase}')
    if 'or another allocation fails while the transfer is prepared' not in merged:
        sys.exit('rule "builder header": the X3 @return did not merge')
    return merged, 'builder header: "created any" in the stack\'s `try_create` paragraph'


def rule_accumulation_test(n, ours, base, theirs):
    """X3 renames one test; from ONE_FORM the stack changed the tag on the line below it."""
    if n < ONE_FORM:
        return ours_where_conflicting(ours, base, theirs, 0, 'accumulation test before the one form'), None
    merged = ours_where_conflicting(ours, base, theirs, 1, 'accumulation test')
    merged = swap(merged,
                  'TEST_CASE("a refused direct scratch allocation uses the smaller bounded HOST workspace",\n'
                  '          "[dynamic_filter][construction][mgpu][multi_gpu]")\n',
                  'TEST_CASE("a publication whose root merge scratch is refused goes through pinned HOST memory",\n'
                  '          "[dynamic_filter][construction][mgpu][multi_gpu]")\n', 'accumulation test name')
    return merged, 'accumulation test: X3 test name over the [construction] tag'


def rule_union_test(n, ours, base, theirs):
    """Until ONE_FORM the X3 changes merge cleanly (the shared-geometry `try_create` that `create_under` calls
    exists). From ONE_FORM the stack has [construction] tags and only the per-key `try_create`."""
    if n < ONE_FORM:
        return ours_where_conflicting(ours, base, theirs, 0, 'union test before the one form'), None
    s = ours_where_conflicting(ours, base, theirs, 3, 'union test')
    # Conflict 1: X3 drops a tag from a line whose first tags the stack changed.
    s = swap(s, '  "[dynamic_filter][construction][union_transfer][accumulation_workspace][multi_gpu]")\n',
             '  "[dynamic_filter][construction][union_transfer][multi_gpu]")\n', 'union test tag')
    # Conflict 2: X3 moves the validation test's `create` lambda into the helper `create_under` and its size check
    # into a new test; the stack's lambda calls the per-key `try_create`, so the helper does.
    s = swap(s,
             '  auto const blocks = acc::bloom_geometry(8000).blocks;\n'
             '  auto const create = [&](std::span<std::uint8_t const> ids) {\n'
             '    return builder_type::try_create({{0, cudf::data_type{cudf::type_id::INT32}, blocks},\n'
             '                                     {1, cudf::data_type{cudf::type_id::INT64}, blocks}},\n'
             '                                    fixture.spaces,\n'
             '                                    ids);\n'
             '  };\n'
             '  REQUIRE_THROWS_AS(create(joined), op::detail::accumulation_invariant_error);\n'
             '  // One id too few, although it joins no two GPUs.\n'
             '  REQUIRE_THROWS_AS(create(std::span{acc::separate_gpus}.first(devices - 1)),\n'
             '                    op::detail::accumulation_invariant_error);\n',
             '  REQUIRE_THROWS_AS(create_under(fixture, joined), op::detail::accumulation_invariant_error);\n',
             'union test validation')
    s = swap(s,
             '  return builder_type::try_create(\n'
             '    {{0, cudf::data_type{cudf::type_id::INT32}}, {1, cudf::data_type{cudf::type_id::INT64}}},\n'
             '    acc::bloom_geometry(8000),\n'
             '    fixture.spaces,\n'
             '    islands);\n',
             '  auto const blocks = acc::bloom_geometry(8000).blocks;\n'
             '  return builder_type::try_create({{0, cudf::data_type{cudf::type_id::INT32}, blocks},\n'
             '                                   {1, cudf::data_type{cudf::type_id::INT64}, blocks}},\n'
             '                                  fixture.spaces,\n'
             '                                  islands);\n', 'union test create_under')
    # Conflict 3: X3 renames a test whose tag line the stack changed.
    s = swap(s, 'TEST_CASE("concurrent publications share the host OR workers and stay exact",\n',
             'TEST_CASE("concurrent publications from several roots stay exact",\n', 'union test name')
    # The two tests X3 adds carry the stack's tag.
    s = swap(s, '[dynamic_filter][multi_partition][union_transfer]', '[dynamic_filter][construction][union_transfer]',
             'union test new tags', times=2)
    for left in ('[multi_partition]', 'auto const create = ', ' create(', 'accumulation_workspace'):
        if left in s:
            sys.exit(f'rule "union test": left over: {left}')
    return s, ('union transfer test: X3 tests with [construction] tags, `create_under` over the per-key `try_create`')


# Per file: a phrase that names, in the stack's rewritten document, the paragraph of each line X3 changed.
DOC_ANCHORS = {
    DF_DOC: ('hands the partials to `unite` (`src/op/dynamic_filter/detail/union_transfer.hpp`)',
             'For chunk size `C`, the merge scratch of an island with `S` contributing GPUs',
             'publication copies device to device inside every'),
    MGPU_DOC: ('share `memory::enqueue_device_copy`. It checks the actual source pool',
               '| `src/cuda/union_transfer.cu` (`unite`, called by `accumulated_bloom_builder::finish`) |'),
}

# Word conflicts: X3 and the stack reworded the same words. anchor -> (conflicts, the stack's words, both changes).
DOC_WORD_CONFLICTS = {
    DOC_ANCHORS[MGPU_DOC][0]: (
        1, 'only a window refused at its smallest size ends the optional attempt',  # stack: "declines" -> "ends"
        'only a window refused at one chunk in flight, or another failed allocation of the preparation, ends the '
        'optional attempt'),
}


def rule_doc(path):
    def rule(n, ours, base, theirs):
        """The paragraphs X3 rewords are single lines. From DOCS the stack rewrote other parts of the same lines
        (and moved them), so a line merge conflicts: merge each such line word by word instead, 3-way."""
        if n < DOCS:
            return ours_where_conflicting(ours, base, theirs, 0, f'{path} before the docs commit'), None
        o, b, t = ours.split('\n'), base.split('\n'), theirs.split('\n')
        if len(b) != len(t):
            sys.exit(f'rule "{path}": X3 adds or removes lines')
        changed = [i for i in range(len(b)) if b[i] != t[i]]
        if len(changed) != len(DOC_ANCHORS[path]):
            sys.exit(f'rule "{path}": {len(changed)} lines changed, {len(DOC_ANCHORS[path])} anchors')
        for i, anchor in zip(changed, DOC_ANCHORS[path]):
            at = [k for k, line in enumerate(o) if anchor in line]
            if anchor not in b[i] or anchor not in t[i] or len(at) != 1:
                sys.exit(f'rule "{path}": anchor "{anchor}" names {len(at)} lines of the stack')
            split = lambda line: '\n'.join(line.split(' ')) + '\n'
            expected, old_words, new_words = DOC_WORD_CONFLICTS.get(anchor, (0, None, None))
            merged, conflicts = merge3(split(o[at[0]]), split(b[i]), split(t[i]))
            if conflicts != expected:
                sys.exit(f'rule "{path}": word merge of "{anchor}" has {conflicts} conflicts, expected {expected}')
            merged = ' '.join(merge3(split(o[at[0]]), split(b[i]), split(t[i]), favor_ours=True)[0][:-1].split('\n'))
            o[at[0]] = swap(merged, old_words, new_words, f'{path} word conflict') if expected else merged
        return '\n'.join(o), f'{path.split("/")[-1]}: X3 wording merged word by word into the stack\'s paragraphs'
    return rule


DELTA_RULES = {BUILDER_HPP: rule_builder_hpp, ACCUMULATION_TEST: rule_accumulation_test, UNION_TEST: rule_union_test,
               DF_DOC: rule_doc(DF_DOC), MGPU_DOC: rule_doc(MGPU_DOC)}


def rule_publisher_delta(n, ours, base, theirs):
    """X3 renames the local `host_staged` to `crossed_host` in three hunks. From UNIFIED the stack's publisher reads
    the constructed filters there instead (all three conflict; D2 below rewrites those reads)."""
    return ours_where_conflicting(ours, base, theirs, 0 if n < UNIFIED else 3, 'publisher')


# ---- 2. D2 -------------------------------------------------------------------------------------------------------

BLOOM_TRANSFER_BLOCK = (
    '  /**\n'
    '   * @brief How the Bloom arrays of one publication reached every replica GPU\n'
    '   */\n'
    '  struct bloom_transfer {\n'
    '    /** @brief `accumulated_bloom_builder::publication::crossed_host` */\n'
    '    bool crossed_host;\n'
    '    /** @brief `accumulated_bloom_builder::publication::degraded` */\n'
    '    bool degraded;\n'
    '  };\n'
    '\n')
BLOOM_TRANSFER_TRAILING = (
    '  /**\n'
    '   * @brief How the Bloom arrays of one publication reached every replica GPU\n'
    '   */\n'
    '  struct bloom_transfer {\n'
    '    bool crossed_host;  ///< `accumulated_bloom_builder::publication::crossed_host`\n'
    '    bool degraded;  ///< `accumulated_bloom_builder::publication::degraded`\n'
    '  };\n'
    '\n')
CONSTRUCTED_FILTERS = '  /**\n   * @brief Everything `finish` constructed\n   */\n  struct constructed_filters {\n'
BLOOM_MEMBER_DOC = 'How the Bloom arrays were transferred; nullopt when no key planned a Bloom filter'


def d2_construction_hpp(n, s):
    """One optional `bloom_transfer` for the two Bloom members, in the comment form the commit uses."""
    if n < STYLE_1:
        s = swap(s,
                 '    /** @brief Whether the Bloom arrays crossed pinned HOST memory; nullopt when no key planned a\n'
                 '     * Bloom filter */\n'
                 '    std::optional<bool> bloom_crossed_host;\n'
                 '    /** @brief `accumulated_bloom_builder::publication::degraded` */\n'
                 '    bool bloom_degraded = false;\n',
                 f'    /** @brief {BLOOM_MEMBER_DOC} */\n'
                 '    std::optional<bloom_transfer> bloom;\n', 'constructed_filters (block comments)')
        return swap(s, CONSTRUCTED_FILTERS, BLOOM_TRANSFER_BLOCK + CONSTRUCTED_FILTERS, 'bloom_transfer (block)')
    s = swap(s,
             '    std::optional<bool> bloom_crossed_host;  ///< Whether the Bloom arrays crossed pinned HOST\n'
             '                                             ///< memory; nullopt when no key planned a Bloom filter\n'
             '    bool bloom_degraded = false;             ///< `accumulated_bloom_builder::publication::degraded`\n',
             '    std::optional<bloom_transfer> bloom;  ///< nullopt when no key planned a Bloom filter\n',
             'constructed_filters (trailing comments)')
    return swap(s, CONSTRUCTED_FILTERS, BLOOM_TRANSFER_TRAILING + CONSTRUCTED_FILTERS, 'bloom_transfer (trailing)')


def d2_construction_cpp(n, s):
    return swap(s,
                '    result.bloom_crossed_host = blooms->crossed_host;\n'
                '    result.bloom_degraded     = blooms->degraded;\n',
                '    result.bloom = bloom_transfer{.crossed_host = blooms->crossed_host, .degraded = blooms->degraded};\n',
                'construction finish')


def d2_publisher(n, s):
    """Readers: the two counters and the log line. A key's `bloom` plan is in scope below, hence `transfer`."""
    s = swap(s,
             '      bool const host_staged = constructed->bloom_crossed_host.value_or(false);\n'
             '      auto const& planned    = construction->plan().keys;\n',
             '      auto const& transfer = constructed->bloom;\n'
             '      auto const& planned = construction->plan().keys;\n', 'publisher transfer')
    s = swap(s,
             '          !constructed->bloom_crossed_host   ? "none"\n'
             '          : *constructed->bloom_crossed_host ? "through pinned HOST memory"\n'
             '                                             : "without pinned HOST memory",\n',
             '          !transfer ? "none" : transfer->crossed_host ? "through pinned HOST memory" : '
             '"without pinned HOST memory",\n', 'publisher log')
    return swap(s,
                '      outcome.accumulation_publications_host_staged = published && host_staged ? 1 : 0;\n'
                '      outcome.accumulation_publications_degraded = published && constructed->bloom_degraded ? 1 : 0;\n',
                '      outcome.accumulation_publications_host_staged = published && transfer && transfer->crossed_host ? 1 : 0;\n'
                '      outcome.accumulation_publications_degraded = published && transfer && transfer->degraded ? 1 : 0;\n',
                'publisher counters')


FINISH_BLOOMS_COMMENT = {
    False: "/// Constructs Bloom filters for the fixture's two key columns from one batch on each of its GPUs and\n"
           '/// finishes on GPU 0, whose task takes its scratch from @p scratch.\n',
    True: '/**\n'
          " * @brief Constructs Bloom filters for the fixture's two key columns from one batch on each of its\n"
          ' * GPUs and finishes on GPU 0, whose task takes its scratch from `scratch`.\n'
          ' */\n',
}
FINISH_BLOOMS = '''op::build_filter_construction::constructed_filters finish_blooms(
  acc::fixture const& fixture, rmm::device_async_resource_ref scratch)
{
  cons::join const subject{
    fixture,
    {cudf::data_type{cudf::type_id::INT32}, cudf::data_type{cudf::type_id::INT64}},
    /*l2=*/0,
    /*zone_maps=*/false};
  std::vector<acc::batch_ptr> batches;
  for (std::size_t device = 0; device < fixture.devices; ++device) {
    batches.push_back(
      fixture.make_batch(static_cast<int>(device), static_cast<std::int64_t>(device) * 1000, 600));
  }
  auto construction = create(fixture, subject, batches);
  for (auto const& planned : construction.plan().keys) {
    REQUIRE(std::holds_alternative<op::bloom_membership>(planned.membership));
  }
  auto certified        = acc::fixture::certify(batches);
  auto const& inventory = std::get<op::complete_build_inventory>(certified);
  for (std::size_t device = 0; device < fixture.devices; ++device) {
    rmm::cuda_set_device_raii guard{rmm::cuda_device_id{static_cast<int>(device)}};
    auto const& batch = batches[device];
    auto source       = batch->to_read_only();
    auto const view   = sirius::get_cudf_table_view(source);
    auto const stream = fixture.task_stream(static_cast<int>(device));
    auto const index =
      static_cast<std::size_t>(inventory.find(batch->get_batch_id()) - inventory.batches().data());
    auto const ticket = construction.reserve(
      index, rmm::cuda_device_id{static_cast<int>(device)}, op::batch_key_facts::of(view));
    REQUIRE(ticket);
    REQUIRE(construction.contribute(
      *ticket, view, stream, fixture.gpu(static_cast<int>(device)).get_default_allocator()));
    stream.sync();
  }
  rmm::cuda_set_device_raii guard{rmm::cuda_device_id{0}};
  auto finished = construction.finish(
    {.space = fixture.gpu(0), .stream = fixture.publication_stream(0), .scratch = scratch});
  REQUIRE(finished);
  return std::move(*finished);
}

'''
BLOOM_TRANSFER_TESTS = '''
TEST_CASE("finish reports a Bloom transfer only when a key planned a Bloom filter",
          "[dynamic_filter][construction]")
{
  acc::fixture fixture;
  SECTION("no key planned a Bloom filter")
  {
    auto const stream  = fixture.publication_stream(0);
    auto const int64   = cudf::data_type{cudf::type_id::INT64};
    auto const keys    = make_column(int64, values<std::int64_t>(600), stream);
    auto const batches = cons::make_batches(fixture, {{keys->view()}});
    auto construction =
      create(fixture, cons::join{fixture, {int64}, cons::l2_bytes(), true}, batches);
    REQUIRE(std::holds_alternative<op::exact_membership>(construction.plan().keys[0].membership));
    contribute_all(fixture, construction, batches);
    auto const finished = finish(fixture, construction);
    REQUIRE(finished.keys[0].membership);
    REQUIRE_FALSE(finished.bloom);
  }
  SECTION("Bloom filters on one GPU move nothing")
  {
    auto const finished = finish_blooms(fixture, fixture.gpu(0).get_default_allocator());
    REQUIRE(finished.bloom);
    CHECK_FALSE(finished.bloom->crossed_host);
    CHECK_FALSE(finished.bloom->degraded);
  }
}

TEST_CASE("finish reports whether the Bloom arrays crossed HOST memory and whether workspace was replaced",
          "[dynamic_filter][construction][multi_gpu]")
{
  if (!sirius::test::has_gpus(2)) { return; }
  SECTION("GPUs of one island copy device to device")
  {
    acc::fixture fixture({.devices = 2});
    if (!acc::has_pool_access(fixture.spaces)) { return; }
    auto const finished = finish_blooms(fixture, fixture.gpu(0).get_default_allocator());
    REQUIRE(finished.bloom);
    CHECK_FALSE(finished.bloom->crossed_host);
    CHECK_FALSE(finished.bloom->degraded);
  }
  SECTION("GPUs of different islands exchange through the host")
  {
    // Memory resources that are not pools grant no access, so each GPU is an island of its own.
    acc::fixture fixture({.devices = 2, .gpu_resource_factory = [](int device, std::size_t) {
                            rmm::cuda_set_device_raii guard{rmm::cuda_device_id{device}};
                            return ::cuda::mr::any_resource<::cuda::mr::device_accessible>{
                              rmm::mr::cuda_memory_resource{}};
                          }});
    REQUIRE_FALSE(acc::pool_access_available(fixture.spaces));
    auto const finished = finish_blooms(fixture, fixture.gpu(0).get_default_allocator());
    REQUIRE(finished.bloom);
    CHECK(finished.bloom->crossed_host);
    CHECK_FALSE(finished.bloom->degraded);
  }
  SECTION("refused merge scratch splits the island, whose GPUs then exchange through the host")
  {
    acc::fixture fixture({.devices = 2});
    if (!acc::has_pool_access(fixture.spaces)) { return; }
    // GPU 1 contributed, so GPU 0 merges its arrays and asks the task's allocator for scratch.
    rmm::mr::limiting_resource_adaptor refusing{
      cuda::mr::any_resource<cuda::mr::device_accessible>{fixture.gpu(0).get_default_allocator()}, 0};
    auto const finished = finish_blooms(fixture, rmm::device_async_resource_ref{refusing});
    REQUIRE(finished.bloom);
    CHECK(finished.bloom->crossed_host);
    CHECK(finished.bloom->degraded);
  }
}
'''


def d2_construction_test(n, s):
    """The new tests of `constructed_filters::bloom`: a helper in the anonymous namespace, two tests at the end."""
    s = swap(s, '#include <rmm/mr/cuda_async_memory_resource.hpp>\n',
             '#include <rmm/mr/cuda_async_memory_resource.hpp>\n'
             '#include <rmm/mr/cuda_memory_resource.hpp>\n'
             '#include <rmm/mr/limiting_resource_adaptor.hpp>\n', 'construction test includes')
    anchor = '}  // namespace\n\nTEST_CASE("filters from any split equal one batch'
    s = swap(s, anchor, FINISH_BLOOMS_COMMENT[n >= STYLE_1] + FINISH_BLOOMS + anchor, 'construction test helper')
    return s + BLOOM_TRANSFER_TESTS


# ---- 3. format ---------------------------------------------------------------------------------------------------

def format_join_planner(n, s):
    """The stack's first commit assigns `hj.dynamic_filter_signature` right after `auto& hj = *join;`, which makes
    clang-format align the `=` of the long `make_hash_join` statement above with them and misplace its arguments.
    A blank line after that statement ends the alignment run; clang-format then leaves the call as main has it."""
    return swap(s,
                '                                .dynamic_filter_stats_sink = stats});\n'
                '    auto& hj',
                '                                .dynamic_filter_stats_sink = stats});\n'
                '\n'
                '    auto& hj', 'planner blank line')


# file -> (first commit with the defect, what clang-format repairs there)
FORMAT_FROM = {
    JOIN_PLANNER: (FIRST, 'planner: blank line after the `make_hash_join` statement (clang-format clean)'),
    CONSTRUCTION_HPP: (UNIFIED, 'build_filter_construction.hpp: over-long `publication_root` comment line wrapped'),
    CONSTRUCTION_PLAN_HPP: (UNIFIED, 'construction_plan.hpp: `construction_limits` members as clang-format aligns them'),
    CONFIG_TEST: (RETIRE, 'test_config_create.cpp: the shortened CAPTURE chain as clang-format wraps it'),
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--xfer', default='prod/xfer-main', help='X3: the round-3 transfer head')
    ap.add_argument('--prefix', default='prod/stack4')
    ap.add_argument('--log', default=os.path.join(HERE, 'build_stack4.log'))
    args = ap.parse_args()
    x3 = args.xfer

    old = git('rev-list', '--reverse', f'{X}..{OLD}').stdout.decode().split()
    assert len(old) == 25
    if git('merge-base', '--is-ancestor', X, x3, check=False).returncode == 0:
        sys.exit(f'{x3} still contains X2 ({X}): not the round-3 transfer head')
    delta_files = git('diff', '--name-only', X, x3).stdout.decode().split()
    assert PUBLISHER in delta_files and not {CONSTRUCTION_HPP, CONSTRUCTION_CPP, CONSTRUCTION_TEST} & set(delta_files)
    assert not set(FORMAT_FROM) & set(delta_files)

    index = tempfile.NamedTemporaryFile(delete=False).name
    os.unlink(index)
    env = dict(os.environ, GIT_INDEX_FILE=index)

    def put(path, content):
        h = git('hash-object', '-w', '--stdin', data=content.encode()).stdout.decode().strip()
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    def put_blob(path, h):
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    parent = git('rev-parse', x3).stdout.decode().strip()
    log = [f"# X2={git('rev-parse', '--short=8', X).stdout.decode().strip()} X3={parent[:8]} ({x3}, tree "
           f"{git('rev-parse', '--short=8', x3 + '^{tree}').stdout.decode().strip()}) old={old[-1][:8]}"]
    heads = {}
    noted = set()

    def note(notes, message):
        """Each adaptation is named at the first commit it applies to."""
        if message and message not in noted:
            noted.add(message)
            notes.append(message)

    for n, c in enumerate(old, start=1):
        notes = []
        git('read-tree', c, env=env)
        # 1. X3 - X2
        for f in delta_files:
            tb, xb, pb = blob(c, f), blob(X, f), blob(x3, f)
            if tb == xb:
                put_blob(f, pb)  # the stack has not changed the file (yet): X3 version
                continue
            if f == PUBLISHER:
                merged = rule_publisher_delta(n, text(tb), text(xb), text(pb))
                if n >= UNIFIED:
                    merged = formatted(f, d2_publisher(n, merged), 'publisher')
                    note(notes, 'publisher: counters and log read `constructed->bloom` (D2); local `host_staged` gone')
            elif f in DELTA_RULES:
                merged, message = DELTA_RULES[f](n, text(tb), text(xb), text(pb))
                note(notes, message)
            else:
                merged = ours_where_conflicting(text(tb), text(xb), text(pb), 0, f)
            if f.endswith(('.cpp', '.hpp', '.cu')):
                includes = [l for l in merged.split('\n') if l.startswith('#include')]
                assert len(includes) == len(set(includes)), f'duplicate include in {f}'
            put(f, merged)
        # 2. D2 in the stack's own files
        if n >= CONSTRUCTION:
            for f, rule in ((CONSTRUCTION_HPP, d2_construction_hpp), (CONSTRUCTION_CPP, d2_construction_cpp),
                            (CONSTRUCTION_TEST, d2_construction_test)):
                before = text(blob(c, f))
                if f != CONSTRUCTION_HPP or n < FORMAT_FROM[f][0]:
                    assert clang_format(f, before) == before, f'{f} at {n} was not clean'
                put(f, formatted(f, rule(n, before), f))
            note(notes, 'build_filter_construction.{hpp,cpp}: `std::optional<bloom_transfer> bloom` for '
                        '`bloom_crossed_host` + `bloom_degraded` (D2); test_build_filter_construction.cpp: `finish_blooms`'
                        ' and two tests of every state of `bloom`')
        # 3. format
        for f, (first, message) in FORMAT_FROM.items():
            if n < first:
                continue
            s = text(git('ls-files', '-s', '--', f, env=env).stdout.decode().split()[1])
            if f == JOIN_PLANNER:
                s = format_join_planner(n, s)
            original = text(blob(c, f))
            if clang_format(f, original) != original:
                note(notes, message)  # otherwise the stack repaired the file itself from this commit on
            put(f, formatted(f, s, f))
        tree = git('write-tree', env=env).stdout.decode().strip()
        # checks
        left = git('grep', '-n', '-E', DELETED, tree, '--', 'src', 'test/cpp', 'docs', check=False).stdout.decode()
        left += git('grep', '-n', '-E', DELETED_IN_PUBLISHER, tree, '--', 'src/op/dynamic_filter', check=False).stdout.decode()
        if left:
            sys.exit(f'commit {n}: deleted names are still used:\n{left}')
        for line in git('diff', '--raw', '--no-abbrev', x3, tree).stdout.decode().splitlines():
            meta, path = line.split('\t')
            new_blob = meta.split()[3]
            if path.endswith(('.cpp', '.hpp', '.cu', '.cuh', '.h')) and set(new_blob) != {'0'}:
                s = text(new_blob)
                if clang_format(path, s) != s:
                    sys.exit(f'commit {n}: {path} is not clang-format clean')
        fmt = git('log', '-1', '--format=%an%x00%ae%x00%aI%x00%cn%x00%ce%x00%cI', c).stdout.decode().strip().split('\0')
        cenv = dict(os.environ, GIT_AUTHOR_NAME=fmt[0], GIT_AUTHOR_EMAIL=fmt[1], GIT_AUTHOR_DATE=fmt[2],
                    GIT_COMMITTER_NAME=fmt[3], GIT_COMMITTER_EMAIL=fmt[4], GIT_COMMITTER_DATE=fmt[5])
        message = git('cat-file', 'commit', c).stdout.split(b'\n\n', 1)[1]  # byte-identical (`%B` appends a newline)
        parent = git('commit-tree', tree, '-p', parent, data=message, env=cenv).stdout.decode().strip()
        subject = message.decode().split('\n')[0]
        log.append(f'{n:2d} {c[:8]} -> {parent[:8]} tree {tree[:8]} | {subject} | ' + ('; '.join(notes) if notes else '-'))
        if n in (14, 25):
            heads['2569' if n == 14 else '2570'] = parent
    os.unlink(index)
    for pr, head in heads.items():
        git('update-ref', f'refs/heads/{args.prefix}-{pr}-on-xfer', head)
        log.append(f'{args.prefix}-{pr}-on-xfer = {head}')
    with open(args.log, 'w') as f:
        f.write('\n'.join(log) + '\n')
    print('\n'.join(log))


if __name__ == '__main__':
    main()
