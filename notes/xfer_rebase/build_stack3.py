#!/usr/bin/env python3
"""Rebuilds the construction stack (#2569, #2570) over the round-2 transfer PR, one tree per commit.

Usage: build_stack3.py [--xfer prod/xfer-main] [--prefix prod/stack3] [--log FILE]
  result: <prefix>-2569-on-xfer (X'' + 14 commits), <prefix>-2570-on-xfer (+ 11 commits)

X' = prod/xfer-main-round1 (the transfer head the tested stack prod/stack2-* sits on), X'' = --xfer.
For every commit c of X'..prod/stack2-2570-on-xfer the new tree is tree(c) + (X'' - X'), per file, 3-way. Where the
stack's version of a file differs so that the 3-way merge conflicts or merges into text that no longer means the same,
a named rule below applies the same transformation; a rule asserts the text it replaces and the script stops if it
does not apply exactly. Every tree is then searched for the names X'' deleted. Messages, authors, committers and both
dates are those of c. No hand-written input file: the union transfer test is derived from X'' by rules.
"""
import argparse
import os
import subprocess
import sys
import tempfile
import textwrap

REPO = '/opt/dlami/nvme/dfperf/repo'
HERE = os.path.dirname(os.path.abspath(__file__))
X, OLD = 'prod/xfer-main-round1', 'prod/stack2-2570-on-xfer'

UNION_TEST = 'test/cpp/operator/test_dynamic_filter_union_transfer.cpp'
TEST_UTILS = 'test/cpp/operator/dynamic_filter_accumulation_test_utils.hpp'
BLOOM_CU = 'src/cuda/sirius_dynamic_bloom_filter.cu'
BUILDER_HPP = 'src/op/dynamic_filter/detail/accumulated_bloom_builder.hpp'
CONSTRUCTION_HPP = 'src/op/dynamic_filter/build_filter_construction.hpp'
CONSTRUCTION_CPP = 'src/op/dynamic_filter/build_filter_construction.cpp'
PUBLISHER = 'src/op/dynamic_filter/dynamic_filter_publisher.cpp'
DF_DOC = 'docs/super-sirius/dynamic-filters.md'
PER_KEY = 6  # "accumulate Bloom filters for every key type": second `try_create` (per-key blocks) + private `create`
CONSTRUCTION = 8  # "construct filters from certified batches": adds build_filter_construction.{hpp,cpp}
STYLE_1 = 9  # "unify doc comments and UPPER_CASE enumerators": `///<` members in build_filter_construction.hpp
UNIFIED = 15  # "construct at every build PARTITION": the publisher publishes constructed filters
ONE_FORM = 17  # "delete the one-shot deposit path": shared-geometry `try_create` deleted, [construction] tags
DOCS = 19  # "document unified construction"
STYLE_2 = 21  # "unify doc comments in unified construction": backticks for parameter names in the builder header
# Names X'' deleted; no tree may keep one (`route_class` etc. are other things, hence the exact forms).
DELETED = (r'publication_route|route_text|finish_impl|builder_access|accumulated_bloom_test_access|'
           r'accumulated_bloom_finish_options|union_or_runner|peer_copies|inline_host_or_executor|'
           r'host_or_workers::shared|(published|constructed|result|blooms)->route\b|result\.route\b')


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


def fill(sentences, prefix):
    return textwrap.fill(sentences, width=100, initial_indent=prefix, subsequent_indent=prefix,
                         break_long_words=False, break_on_hyphens=False) + '\n'


# ---- rules -------------------------------------------------------------------------------------------------------

ISLANDS_PARAMETER = 'std::span<std::uint8_t const> islands'


def rule_bloom_cu(n, ours, base, theirs):
    """X'' moves the test grouping from `finish_impl` to `try_create`, validated there. The stack has a second
    `try_create` (per-key blocks; the only one from ONE_FORM) and both end in the private `create`, where the islands
    are computed: the 3-way merge puts the one validation there, so `create` takes the grouping from both forms."""
    if n < PER_KEY:
        merged = ours_where_conflicting(ours, base, theirs, 0, 'bloom .cu before the per-key builder')
        if '::create(' in merged:
            sys.exit('rule "bloom .cu": unexpected `create`')
        return merged, None
    # ONE_FORM deleted the shared-geometry `try_create` whose signature X'' extends: that conflict keeps the deletion.
    merged = ours_where_conflicting(ours, base, theirs, 0 if n < ONE_FORM else 1, 'bloom .cu')
    merged = swap(merged,
                  'accumulated_bloom_builder::try_create(\n'
                  '  std::vector<key> keys, std::span<dynamic_filter_replica_space const> targets)\n{',
                  'accumulated_bloom_builder::try_create(\n'
                  '  std::vector<key> keys,\n'
                  '  std::span<dynamic_filter_replica_space const> targets,\n'
                  f'  {ISLANDS_PARAMETER})\n{{', 'per-key try_create definition')
    merged = swap(merged,
                  '  return create(std::make_unique<impl>(std::move(keys), std::move(shapes), std::move(domains)),\n'
                  '                targets);\n',
                  '  return create(std::make_unique<impl>(std::move(keys), std::move(shapes), std::move(domains)),\n'
                  '                targets,\n'
                  '                islands);\n', 'try_create -> create', times=2 if n < ONE_FORM else 1)
    merged = swap(merged,
                  'accumulated_bloom_builder::create(\n'
                  '  std::unique_ptr<impl> state, std::span<dynamic_filter_replica_space const> targets)\n{',
                  'accumulated_bloom_builder::create(\n'
                  '  std::unique_ptr<impl> state,\n'
                  '  std::span<dynamic_filter_replica_space const> targets,\n'
                  f'  {ISLANDS_PARAMETER})\n{{', 'create definition')
    if merged.count('the islands join GPUs without mutual pool access') != 1:
        sys.exit('rule "bloom .cu": not exactly one validation of the grouping')
    return merged, ('bloom .cu: `islands` on the per-key `try_create`' + (' too' if n < ONE_FORM else '')
                    + ', one validation in `create`; `finish_impl` deleted')


THROW_KEYS = ('   * @throw accumulation_invariant_error if a key has no blocks, an unsupported type, or sizes that\n'
              '   * overflow\n')
GROUPED_X1 = ('The GPUs are grouped by mutual pool access (`sirius::memory::peer_islands`) once, here; `finish` copies '
              'device to device inside those groups.')
GROUPED_X2 = ('The GPUs are grouped into islands of mutual pool access (`sirius::memory::peer_islands`) once, here; '
              "`finish` copies device to device inside an island. The host OR helper threads of the GPUs' "
              '`sirius_memory_reservation_manager`, if it started any, are borrowed for `finish`.')


def rule_builder_hpp(n, ours, base, theirs):
    """Same as the .cu. Until ONE_FORM the shared-geometry form documents `islands` (clean merge) and the per-key
    form refers to it; from ONE_FORM the per-key form is the only one, its comment has no @param list, so the
    grouping is described in its paragraph (parameter names as the commit writes them: @p, backticks from STYLE_2)."""
    if n < PER_KEY:
        raise AssertionError('the stack does not change the builder header before the per-key builder')
    decl = lambda s: swap(swap(
        s,
        'try_create(\n    std::vector<key> keys, std::span<dynamic_filter_replica_space const> targets);\n',
        'try_create(\n    std::vector<key> keys,\n    std::span<dynamic_filter_replica_space const> targets,\n'
        f'    {ISLANDS_PARAMETER} = {{}});\n', 'per-key try_create declaration'),
        'create(\n    std::unique_ptr<impl> state, std::span<dynamic_filter_replica_space const> targets);\n',
        'create(\n    std::unique_ptr<impl> state,\n    std::span<dynamic_filter_replica_space const> targets,\n'
        f'    {ISLANDS_PARAMETER});\n', 'create declaration')
    if n < ONE_FORM:
        merged = decl(ours_where_conflicting(ours, base, theirs, 0, 'builder header'))
        merged = swap(merged, THROW_KEYS,
                      '   * @throw accumulation_invariant_error if a key has no blocks, an unsupported type, or sizes that\n'
                      '   * overflow, or for islands that the shared-geometry form refuses\n', 'per-key @throw')
        return merged, 'builder header: `islands` on the per-key `try_create` too'
    # Conflicts: the @param list X'' extends (the stack deleted it with the shared-geometry form), the declaration,
    # and from STYLE_2 the paragraph the style commit reflowed.
    merged = decl(ours_where_conflicting(ours, base, theirs, 2 if n < STYLE_2 else 3, 'builder header'))
    p = (lambda name: f'@p {name}') if n < STYLE_2 else (lambda name: f'`{name}`')
    start = merged.index('   * @brief Allocates zeroed arrays on every GPU of')
    start = merged.index('   *\n', start) + len('   *\n')
    end = merged.index('   *\n', start)
    paragraph = ' '.join(line[len('   * '):] for line in merged[start:end].split('\n') if line)
    if n < STYLE_2:
        if GROUPED_X2 not in paragraph:
            sys.exit('rule "builder header": the paragraph did not merge to the X\'\' sentences')
    else:
        if fill(paragraph, '   * ') != merged[start:end]:
            sys.exit('rule "builder header": the paragraph is not filled as expected')
        paragraph = swap(paragraph, GROUPED_X1, GROUPED_X2, 'builder paragraph')
    paragraph += (f' {p("islands")}, unless empty, holds one island id per distinct GPU of {p("targets")}, in their'
                  ' order, and divides the islands of mutual pool access further; tests pass single-GPU islands to'
                  ' publish as a machine without peer access does.')
    merged = merged[:start] + fill(paragraph, '   * ') + merged[end:]
    merged = swap(merged, THROW_KEYS,
                  fill('@throw accumulation_invariant_error if a key has no blocks, an unsupported type, or sizes that '
                       f'overflow, or if {p("islands")} does not hold one id per distinct GPU or joins GPUs without '
                       'mutual pool access', '   * '), 'only try_create @throw')
    return merged, 'builder header: `islands` on the only `try_create`, described in its paragraph'


def rule_publisher(n, ours, base, theirs):
    """X'' reads `publication::crossed_host` and logs it; the stack's publisher (from UNIFIED) reads the constructed
    filters instead, which carry it as `bloom_crossed_host` (nullopt: no key planned a Bloom filter)."""
    if n < UNIFIED:
        return ours_where_conflicting(ours, base, theirs, 0, 'publisher before unified construction'), None
    merged = ours_where_conflicting(ours, base, theirs, 2, 'publisher')
    merged = swap(merged,
                  '      using route = detail::accumulated_bloom_builder::publication_route;\n'
                  '      bool const host_staged =\n'
                  '        constructed->route == route::HOST || constructed->route == route::PEER_AND_HOST;\n'
                  '      auto const& planned = construction->plan().keys;\n',
                  '      bool const host_staged = constructed->bloom_crossed_host.value_or(false);\n'
                  '      auto const& planned    = construction->plan().keys;\n',
                  'publisher host_staged')
    merged = swap(merged,
                  '          constructed->route ? route_text(*constructed->route) : std::string_view{"none"},\n',
                  '          !constructed->bloom_crossed_host   ? "none"\n'
                  '          : *constructed->bloom_crossed_host ? "through pinned HOST memory"\n'
                  '                                             : "without pinned HOST memory",\n', 'publisher log')
    return merged, 'publisher: `host_staged` and the construction log from `bloom_crossed_host`; `route_text` deleted'


def rule_test_utils(n, ours, base, theirs):
    """X'' gives `make_builder` the grouping. From ONE_FORM the stack's `make_builder` creates per-key builders."""
    if n < ONE_FORM:
        return ours_where_conflicting(ours, base, theirs, 0, 'test utils before the one form'), None
    merged = ours_where_conflicting(ours, base, theirs, 1, 'test utils')
    merged = swap(merged,
                  '  fixture const& owner, bloom_geometry_shape const& geometry, std::size_t keys = 2)\n',
                  '  fixture const& owner,\n'
                  '  bloom_geometry_shape const& geometry,\n'
                  '  std::size_t keys                      = 2,\n'
                  '  std::span<std::uint8_t const> islands = {})\n', 'make_builder signature')
    merged = swap(merged, 'builder::try_create(std::move(active), owner.spaces);',
                  'builder::try_create(std::move(active), owner.spaces, islands);', 'make_builder try_create')
    return merged, 'test utils: `make_builder(..., islands)` over the per-key `try_create`'


def union_test(n, xpp_text):
    """The union transfer test from PER_KEY: X'' version with the stack's per-key block counts (its own
    `make_builder` over the per-key `try_create`, one `union_shape` per key), [construction] tags from ONE_FORM."""
    s = xpp_text
    start = s.index('/// The geometry of `keys` arrays of exactly `blocks` Bloom blocks each; mirrors\n')
    end = s.index('/// A builder over `blocks.size()` arrays of `blocks[0]` Bloom blocks each, with the keys of the\n')
    if 'geometry_of(std::size_t blocks, std::size_t keys)\n{' not in s[start:end] or s[start:end].count('\n}\n') != 1:
        sys.exit('rule "union test": geometry_of is not the expected function')
    s = s[:start] + s[end:]
    s = swap(s,
             '/// A builder over `blocks.size()` arrays of `blocks[0]` Bloom blocks each, with the keys of the\n'
             "/// fixture's batches, that publishes under the grouping `islands`; empty for the real one.\n",
             "/// A builder over arrays of `blocks[i]` Bloom blocks, with the keys of the fixture's batches, that\n"
             '/// publishes under the grouping `islands`; empty for the real one.\n', 'union test make_builder comment')
    s = swap(s,
             '  REQUIRE(std::ranges::all_of(blocks, [&](auto count) { return count == blocks[0]; }));\n'
             '  return acc::make_builder(fixture, geometry_of(blocks[0], blocks.size()), blocks.size(), islands);\n',
             '  std::vector<builder_type::key> keys{{0, cudf::data_type{cudf::type_id::INT32}, blocks[0]}};\n'
             '  if (blocks.size() == 2) { keys.push_back({1, cudf::data_type{cudf::type_id::INT64}, blocks[1]}); }\n'
             '  auto result = builder_type::try_create(std::move(keys), fixture.spaces, islands);\n'
             '  REQUIRE(result);\n'
             '  return std::move(*result);\n', 'union test make_builder')
    s = swap(s,
             '/// Whether a publication of `blocks.size()` arrays under one grouping copies through the host.\n',
             '/// Whether a publication of arrays of `blocks[i]` Bloom blocks under one grouping copies through\n'
             '/// the host.\n', 'union test crosses_host comment')
    s = swap(s,
             '  auto const geometry = geometry_of(blocks[0], blocks.size());\n'
             '  std::vector<op::detail::union_shape> const shapes(\n'
             '    blocks.size(), op::detail::union_shape{geometry.raw_bytes, geometry.chunk_bytes});\n',
             '  std::vector<op::detail::union_shape> shapes;\n'
             '  for (auto const count : blocks) {\n'
             '    auto const bytes = count * op::bloom_bytes_per_block;\n'
             '    shapes.push_back({bytes, op::detail::accumulated_bloom_chunk_bytes(bytes)});\n'
             '  }\n', 'union test crosses_host')
    s = swap(s, 'TEST_CASE("the union is exact for arrays from one chunk to many",\n',
             'TEST_CASE("the union is exact for arrays from one chunk to many, of different sizes per key",\n',
             'union test case name')
    s = swap(s, '{3}, {1000, 1000}, {65537, 65537}, {262145}, {2\'293\'763, 2\'293\'763}};',
             '{3}, {3, 1000}, {65537, 3}, {262145, 65537}, {2\'293\'763, 1000}};', 'union test shapes')
    if 'geometry_of' in s:
        sys.exit('rule "union test": geometry_of still used')
    if n >= ONE_FORM:
        # The grouping validation test creates builders itself; the shared-geometry form it calls is gone.
        s = swap(s,
                 '  auto const create = [&](std::span<std::uint8_t const> ids) {\n'
                 '    return builder_type::try_create(\n'
                 '      {{0, cudf::data_type{cudf::type_id::INT32}}, {1, cudf::data_type{cudf::type_id::INT64}}},\n'
                 '      acc::bloom_geometry(8000),\n'
                 '      fixture.spaces,\n'
                 '      ids);\n'
                 '  };\n',
                 '  auto const blocks = acc::bloom_geometry(8000).blocks;\n'
                 '  auto const create = [&](std::span<std::uint8_t const> ids) {\n'
                 '    return builder_type::try_create({{0, cudf::data_type{cudf::type_id::INT32}, blocks},\n'
                 '                                     {1, cudf::data_type{cudf::type_id::INT64}, blocks}},\n'
                 '                                    fixture.spaces,\n'
                 '                                    ids);\n'
                 '  };\n', 'union test grouping validation')
        tags = s.count('[dynamic_filter][multi_partition][union_transfer]')
        s = s.replace('[dynamic_filter][multi_partition][union_transfer]', '[dynamic_filter][construction][union_transfer]')
        if tags == 0 or '[multi_partition]' in s:
            sys.exit('rule "union test": tags')
    return s, ('union transfer test: X\'\' version with per-key block counts'
               + (', [construction] tags, validation test over the per-key `try_create`' if n >= ONE_FORM else ''))


DF_DOC_PHRASES = (
    ('shared `host_or_workers` threads),', '`host_or_workers` threads of the `sirius_memory_reservation_manager`),'),
    ('`finish` reports the route it used (`publication_route`: `NONE`, `PEER`, `PEER_AND_HOST`, `HOST`) and whether',
     '`finish` reports whether the arrays crossed HOST memory and whether'),
    ('and the publication log line names the route.',
     'and the publication log line says whether pinned HOST memory was used.'),
    ("a quarter of the machine's hardware threads,",
     'a quarter of the worker startup CPUs (the CPUs the thread pools start on),'),
    ('parts. The threads are shared by all publications;',
     'parts. The memory manager starts the `T - 1` helper threads once, on those CPUs, and only when its GPUs form '
     'more than one group and `T > 1`; an engine with one GPU, or whose GPUs all reach each other, starts none. The '
     'threads are shared by all publications;'),
)


def rule_df_doc(n, ours, base, theirs):
    """The changed paragraphs are single lines; from DOCS the stack edits the same lines elsewhere: apply the
    X' -> X'' phrase changes to the stack's lines."""
    if n < DOCS:
        return ours_where_conflicting(ours, base, theirs, 0, 'dynamic-filters.md before the docs commit'), None
    merged = ours_where_conflicting(ours, base, theirs, 2, 'dynamic-filters.md')
    expected = base
    for old, new in DF_DOC_PHRASES:
        expected = swap(expected, old, new, 'dynamic-filters.md phrase in X\'')
        if old in merged:
            merged = swap(merged, old, new, 'dynamic-filters.md phrase')
        elif merged.count(new) != 1:
            sys.exit(f'rule "dynamic-filters.md": neither old nor new phrase: {old}')
    if expected != theirs:
        sys.exit('rule "dynamic-filters.md": the phrases are not the whole X\' -> X\'\' change')
    return merged, 'dynamic-filters.md: X\'\' phrases in the stack\'s paragraphs'


DELTA_RULES = {BLOOM_CU: rule_bloom_cu, BUILDER_HPP: rule_builder_hpp, PUBLISHER: rule_publisher,
               TEST_UTILS: rule_test_utils, DF_DOC: rule_df_doc}


def construction_hpp(n, s):
    """`constructed_filters` carried the deleted `publication_route`; it now carries what its consumer reads."""
    if n < STYLE_1:
        return swap(s,
                    '    /** @brief How the Bloom filters reached their replicas, when any key planned one */\n'
                    '    std::optional<detail::accumulated_bloom_builder::publication_route> route;\n',
                    '    /** @brief Whether the Bloom arrays crossed pinned HOST memory; nullopt when no key planned a\n'
                    '     * Bloom filter */\n'
                    '    std::optional<bool> bloom_crossed_host;\n', 'constructed_filters (block comments)')
    return swap(s,
                '    std::vector<constructed_key> keys;     ///< One per planned key, in plan order\n'
                '    dynamic_filter_stats_snapshot counts;  ///< The `filters_skipped_construction_*` counters\n'
                '    std::optional<detail::accumulated_bloom_builder::publication_route>\n'
                '      route;  ///< How the Bloom filters reached their replicas, if any key planned one\n'
                '    bool bloom_degraded = false;  ///< `accumulated_bloom_builder::publication::degraded`\n',
                '    std::vector<constructed_key> keys;       ///< One per planned key, in plan order\n'
                '    dynamic_filter_stats_snapshot counts;    ///< The `filters_skipped_construction_*` counters\n'
                '    std::optional<bool> bloom_crossed_host;  ///< Whether the Bloom arrays crossed pinned HOST\n'
                '                                             ///< memory; nullopt when no key planned a Bloom filter\n'
                '    bool bloom_degraded = false;             ///< `accumulated_bloom_builder::publication::degraded`\n',
                'constructed_filters (trailing comments)')


def construction_cpp(n, s):
    return swap(s,
                '    result.route          = blooms->route;\n'
                '    result.bloom_degraded = blooms->degraded;\n',
                '    result.bloom_crossed_host = blooms->crossed_host;\n'
                '    result.bloom_degraded     = blooms->degraded;\n', 'construction finish')


STACK_ONLY_RULES = {CONSTRUCTION_HPP: construction_hpp, CONSTRUCTION_CPP: construction_cpp}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--xfer', default='prod/xfer-main', help="X'': the round-2 transfer head")
    ap.add_argument('--prefix', default='prod/stack3')
    ap.add_argument('--log', default=os.path.join(HERE, 'build_stack3.log'))
    args = ap.parse_args()
    xpp = args.xfer

    old = git('rev-list', '--reverse', f'{X}..{OLD}').stdout.decode().split()
    assert len(old) == 25
    if git('merge-base', '--is-ancestor', X, xpp, check=False).returncode == 0:
        sys.exit(f'{xpp} still contains X\' ({X}): not the round-2 transfer head')
    delta_files = git('diff', '--name-only', X, xpp).stdout.decode().split()
    assert not set(STACK_ONLY_RULES) & set(delta_files)

    index = tempfile.NamedTemporaryFile(delete=False).name
    os.unlink(index)
    env = dict(os.environ, GIT_INDEX_FILE=index)

    def put(path, content):
        h = git('hash-object', '-w', '--stdin', data=content.encode()).stdout.decode().strip()
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    def put_blob(path, h):
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    parent = git('rev-parse', xpp).stdout.decode().strip()
    log = [f"# X'={git('rev-parse', '--short=8', X).stdout.decode().strip()} X''={parent[:8]} ({xpp}, tree "
           f"{git('rev-parse', '--short=8', xpp + '^{tree}').stdout.decode().strip()}) old={old[-1][:8]}"]
    heads = {}
    for n, c in enumerate(old, start=1):
        notes = []
        git('read-tree', c, env=env)
        for f in delta_files:
            tb, xb, pb = blob(c, f), blob(X, f), blob(xpp, f)
            if tb == xb:
                put_blob(f, pb)  # the stack has not changed the file (yet): X'' version
                continue
            if f == UNION_TEST:
                assert n >= PER_KEY
                merged, note = union_test(n, text(pb))
            elif f in DELTA_RULES:
                merged, note = DELTA_RULES[f](n, text(tb), text(xb), text(pb))
            else:
                merged, note = ours_where_conflicting(text(tb), text(xb), text(pb), 0, f), None
            if note:
                notes.append(note)
            if f.endswith(('.cpp', '.hpp', '.cu')):
                includes = [l for l in merged.split('\n') if l.startswith('#include')]
                assert len(includes) == len(set(includes)), f'duplicate include in {f}'
            put(f, merged)
        if n >= CONSTRUCTION:
            for f, rule in STACK_ONLY_RULES.items():
                put(f, rule(n, text(blob(c, f))))
            notes.append('build_filter_construction.{hpp,cpp}: `route` -> `std::optional<bool> bloom_crossed_host`')
        tree = git('write-tree', env=env).stdout.decode().strip()
        left = git('grep', '-n', '-E', DELETED, tree, '--', 'src/op', 'src/cuda', 'src/memory', 'src/pipeline', 'test/cpp', 'docs', check=False).stdout.decode()
        if left:
            sys.exit(f'commit {n}: names deleted by X\'\' are still used:\n{left}')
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
