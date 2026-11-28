#!/usr/bin/env python3
"""Rebuilds the construction stack (#2569, #2570) over the reviewed transfer PR, one tree per commit.

Usage: build_stack2.py [--prefix prod/stack2] [--log FILE]
  result: <prefix>-2569-on-xfer (X' + 14 commits), <prefix>-2570-on-xfer (+ 11 commits)

For every commit c of the old tested stack (X..OLD, without its two adaptation commits A1 / A2) the new tree is
  tree(c)  +  the adaptation that c's part of the stack needs (A1 before A1, A2 after it), per file, from the first
              commit whose version of the file needs it
           +  (X' - X), per file, 3-way
Every step that is not a clean 3-way merge is one of the named rules below; a rule asserts the text it expects and
the script stops if a rule does not apply exactly. Messages, authors, committers and dates are those of c.
Hand-written input: stack2/union_transfer_V1.cpp (union transfer test: per-key block counts + the `ut::` oracle).
"""
import argparse
import os
import subprocess
import sys
import tempfile

REPO = '/opt/dlami/nvme/dfperf/repo'
HERE = os.path.dirname(os.path.abspath(__file__))
X, XP = 'prod/xfer-main-pre-review', 'prod/xfer-main'
OLD, A1, A2 = 'prod/stack-2570-on-xfer', '91dbc27f', '67aeb069'

UNION_TEST = 'test/cpp/operator/test_dynamic_filter_union_transfer.cpp'
STATS = 'src/op/dynamic_filter/dynamic_filter_stats.hpp'
BLOOM_CU = 'src/cuda/sirius_dynamic_bloom_filter.cu'
BUILDER_HPP = 'src/op/dynamic_filter/detail/accumulated_bloom_builder.hpp'
CONSTRUCTION_HPP = 'src/op/dynamic_filter/build_filter_construction.hpp'
PUBLISHER = 'src/op/dynamic_filter/dynamic_filter_publisher.cpp'
DF_DOC = 'docs/super-sirius/dynamic-filters.md'
MGPU_DOC = 'docs/super-sirius/multi-gpu-architecture.md'
FIRST_PER_KEY_BUILDER = 6  # "accumulate Bloom filters for every key type": builder keys carry their own block count
FIRST_CONSTRUCTION_TAG = 18  # "delete the one-shot deposit path": [multi_partition] -> [construction]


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


def swap(s, old, new, what):
    if s.count(old) != 1:
        sys.exit(f'rule "{what}": expected text found {s.count(old)} times')
    return s.replace(old, new)


# ---- rules (S-numbers: section 5 of IMPL_TRANSFER_PR.md) ---------------------------------------------------------

STATS_CONTROL = (' * that pushed at least one filter; `accumulation_publications_host_staged` counts those whose\n'
                 ' * replicas were staged through HOST memory instead of copied between GPU pools.\n')
STATS_TRANSFER = (' * that pushed at least one filter; `accumulation_publications_host_staged` counts those whose Bloom\n'
                  ' * arrays crossed pinned HOST memory between GPUs that cannot copy to each other directly, and\n'
                  ' * `accumulation_publications_degraded` those whose Bloom transfer was refused workspace and used\n'
                  ' * the host in place of device-to-device copies, or fewer chunks in flight.\n')


def rule_stats(ours, base, theirs):
    """S4: the stack rewrote the counter paragraph with the control stack's two sentences; keep the transfer PR's."""
    return swap(ours, STATS_CONTROL, STATS_TRANSFER, 'S4 stats prose'), 'S4 stats: transfer PR counter sentences kept'


def rule_bloom_cu(ours, base, theirs):
    """S5: the orphan comment that the adaptation deletes does not exist yet in this commit."""
    if "direct transport's bound" in ours:
        sys.exit('rule "S5 orphan comment": comment present but not removable')
    return ours, None


def rule_builder_hpp(ours, base, theirs):
    """S5: `publication_scratch_bytes` doc. Absent before "construct filters from certified batches"; that commit
    writes it with @p, the style commit after it with backticks (then the adaptation merges cleanly)."""
    merged, _ = merge3(ours, base, theirs, favor_ours=True)
    if 'publication_scratch_bytes' not in ours:
        if merged != ours:
            sys.exit('rule "S5 scratch doc": unexpected clean hunk before publication_scratch_bytes exists')
        return ours, None
    old = ('   * @brief An upper bound on the task scratch `finish` takes for @p keys (with their blocks set)\n'
           "   * replicated on @p replicas GPUs: the direct merge's chunk slots for every non-root source.\n")
    new = ('   * @brief An upper bound on the task scratch `finish` takes for @p keys (with their blocks set)\n'
           "   * replicated on @p replicas GPUs: the merge's chunk slots when every other GPU is a source in the\n"
           "   * root's group.\n")
    return swap(merged, old, new, 'S5 scratch doc'), 'S5 builder: publication_scratch_bytes doc (bound per group)'


def rule_construction_hpp(ours, base, theirs):
    """S1 in the block-comment style of the commit that adds the file (the next commit converts to `///<`)."""
    old = ('    /** @brief How the Bloom filters reached their replicas, when any key planned one */\n'
           '    std::optional<detail::accumulated_bloom_builder::publication_transport> transport;\n')
    new = ('    /** @brief How the Bloom filters reached their replicas, when any key planned one */\n'
           '    std::optional<detail::accumulated_bloom_builder::publication_route> route;\n'
           '    /** @brief `accumulated_bloom_builder::publication::degraded` */\n'
           '    bool bloom_degraded = false;\n')
    return swap(ours, old, new, 'S1 constructed_filters'), 'S1 construction.hpp: route + bloom_degraded'


def rule_publisher(ours, base, theirs):
    """The transfer PR's log line names the route; the stack's line reports every constructed filter and has no
    Bloom route when no key planned a Bloom filter. Keep the stack's line, name the route in it."""
    merged, _ = merge3(ours, base, theirs, favor_ours=True)
    old = ('          "[dynamic_filter_publication_session] constructed filters published{}: {} filter(s) "\n'
           '          "pushed to {} target(s), {:.1f} ms after the final contribution.",\n'
           '          host_staged ? " (Bloom through HOST staging)" : "",\n')
    new = ('          "[dynamic_filter_publication_session] constructed filters published (Bloom arrays: {}): "\n'
           '          "{} filter(s) pushed to {} target(s), {:.1f} ms after the final contribution.",\n'
           '          constructed->route ? route_text(*constructed->route) : std::string_view{"none"},\n')
    return swap(merged, old, new, 'publisher log'), 'publisher: construction log names the Bloom route (route_text)'


DF_DOC_PHRASES = (
    ('and the publication log line names HOST staging.', 'and the publication log line names the route.'),
    ('The host OR uses up to `min(8, 2 * contributing groups)` CPU threads for the duration of the publication; '
     'with fewer free cores the publication is slower.',
     "Each host OR is split over up to `min(T, 2 * contributing groups)` CPU threads, where `T` is a quarter of the "
     "machine's hardware threads, at least 1 and at most 8, and over no more threads than the chunk has 128 KiB "
     'parts. The threads are shared by all publications; with fewer free cores a publication is slower.'),
)


def rule_df_doc(ours, base, theirs):
    """Both changed paragraphs are single lines that the stack also edits elsewhere: apply the transfer PR's two
    phrase changes to the stack's lines."""
    merged, _ = merge3(ours, base, theirs, favor_ours=True)
    for old, new in DF_DOC_PHRASES:
        if base.count(old) != 1 or theirs.count(new) != 1 or theirs.count(old) != 0:
            sys.exit('rule "dynamic-filters.md": phrase is not the X -> X\' change')
        merged = swap(merged, old, new, 'dynamic-filters.md phrase')
    return merged, 'dynamic-filters.md: X\' phrases (log names the route, host OR threads) in the stack\'s paragraphs'


def rule_mgpu_doc(ours, base, theirs):
    """One paragraph (one line): the stack rewrites its start (and "decline" -> "end"), X' its end. Keep both."""
    start_x, start_stack = 'Sirius ordinary dynamic-filter replication', "Sirius's replication of exact IN-lists and zone maps"
    line = lambda s, start: [l for l in s.split('\n') if l.startswith(start + ' and late materialization share')]
    (ours_line,), (base_line,), (theirs_line,) = line(ours, start_stack), line(base, start_x), line(theirs, start_x)
    stack_edit = lambda l: l.replace(start_x, start_stack)
    if ours_line != stack_edit(base_line).replace('may decline the optional attempt', 'may end the optional attempt'):
        sys.exit('rule "multi-gpu-architecture.md": the stack changed more than expected')
    new_line = swap(stack_edit(theirs_line), 'declines the optional attempt', 'ends the optional attempt', 'mgpu doc')
    merged, _ = merge3(ours, base, theirs, favor_ours=True)
    return swap(merged, ours_line, new_line, 'mgpu doc'), 'multi-gpu-architecture.md: stack start + X\' end of the paragraph'


FOLD_RULES = {STATS: rule_stats, BLOOM_CU: rule_bloom_cu, BUILDER_HPP: rule_builder_hpp, CONSTRUCTION_HPP: rule_construction_hpp}
DELTA_RULES = {PUBLISHER: rule_publisher, DF_DOC: rule_df_doc, MGPU_DOC: rule_mgpu_doc}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--prefix', default='prod/stack2')
    ap.add_argument('--log', default=os.path.join(HERE, 'build_stack2.log'))
    args = ap.parse_args()

    old = git('rev-list', '--reverse', f'{X}..{OLD}').stdout.decode().split()
    a1, a2 = (git('rev-parse', a).stdout.decode().strip() for a in (A1, A2))
    assert old[14] == a1 and old[26] == a2 and len(old) == 27
    delta_files = git('diff', '--name-only', X, XP).stdout.decode().split()
    fold_files = {a: [f for f in git('show', '--format=', '--name-only', a).stdout.decode().split() if f != UNION_TEST]
                  for a in (a1, a2)}
    v1 = open(os.path.join(HERE, 'stack2', 'union_transfer_V1.cpp')).read()
    v2 = v1.replace('[dynamic_filter][multi_partition][union_transfer]', '[dynamic_filter][construction][union_transfer]')
    assert v1.count('[multi_partition]') == 7 and '[multi_partition]' not in v2

    index = tempfile.NamedTemporaryFile(delete=False).name
    os.unlink(index)
    env = dict(os.environ, GIT_INDEX_FILE=index)

    def put(path, content):
        h = git('hash-object', '-w', '--stdin', data=content.encode()).stdout.decode().strip()
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    def put_blob(path, h):
        git('update-index', '--add', '--cacheinfo', f'100644,{h},{path}', env=env)

    parent = git('rev-parse', XP).stdout.decode().strip()
    log = [f"# X={git('rev-parse', '--short', X).stdout.decode().strip()} X'={parent[:8]} old={old[-1][:8]}"]
    heads = {}
    for n, c in enumerate(old, start=1):
        if c in (a1, a2):
            continue
        notes = []
        git('read-tree', c, env=env)
        # 1. the adaptation commit of this part of the stack, per file
        a = a1 if n < 15 else a2
        for f in fold_files[a]:
            tb, ab = blob(c, f), blob(a + '^', f)
            if tb is None or tb == blob(X, f):
                continue  # not in the stack yet / still the transfer PR's version
            if tb == ab:
                put_blob(f, blob(a, f))
                notes.append(f'{os.path.basename(f)}: adaptation {a[:8]} (identical base)')
                continue
            ours, base, theirs = text(tb), text(ab), text(blob(a, f))
            merged, conflicts = merge3(ours, base, theirs)
            note = f'{os.path.basename(f)}: adaptation {a[:8]} (clean merge)' if merged != ours else None
            if conflicts:
                merged, note = FOLD_RULES[f](ours, base, theirs)
            if merged != ours:
                put(f, merged)
            if note:
                notes.append(note)
        # 2. X' - X, per file
        for f in delta_files:
            tb, xb, pb = blob(c, f), blob(X, f), blob(XP, f)
            if f == UNION_TEST:
                if n < FIRST_PER_KEY_BUILDER:
                    put_blob(f, pb)
                else:
                    put(f, v1 if n < FIRST_CONSTRUCTION_TAG else v2)
                    notes.append('union transfer test: S3 ' + ('per-key block counts' if n < FIRST_CONSTRUCTION_TAG
                                                               else 'per-key block counts, [construction] tags')
                                 + ' with the ut:: oracle')
                continue
            if tb == xb:
                put_blob(f, pb)
                continue
            ours, base, theirs = text(tb), text(xb), text(pb)
            merged, conflicts = merge3(ours, base, theirs)
            if conflicts:
                merged, note = DELTA_RULES[f](ours, base, theirs)
                notes.append(note)
            if f.endswith(('.cpp', '.hpp', '.cu')):
                includes = [l for l in merged.split('\n') if l.startswith('#include')]
                assert len(includes) == len(set(includes)), f'duplicate include in {f}'
            put(f, merged)
        tree = git('write-tree', env=env).stdout.decode().strip()
        fmt = git('log', '-1', '--format=%an%x00%ae%x00%aI%x00%cn%x00%ce%x00%cI', c).stdout.decode().strip().split('\0')
        cenv = dict(os.environ, GIT_AUTHOR_NAME=fmt[0], GIT_AUTHOR_EMAIL=fmt[1], GIT_AUTHOR_DATE=fmt[2],
                    GIT_COMMITTER_NAME=fmt[3], GIT_COMMITTER_EMAIL=fmt[4], GIT_COMMITTER_DATE=fmt[5])
        message = git('log', '-1', '--format=%B', c).stdout
        parent = git('commit-tree', tree, '-p', parent, data=message, env=cenv).stdout.decode().strip()
        subject = message.decode().split('\n')[0]
        log.append(f'{n:2d} {c[:8]} -> {parent[:8]} | {subject} | ' + ('; '.join(notes) if notes else '-'))
        if n in (14, 26):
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
