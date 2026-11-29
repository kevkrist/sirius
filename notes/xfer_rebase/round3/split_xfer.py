#!/usr/bin/env python3
"""Round 3: rebuilds the 3-branch transfer PR stack from the final tree, each change inside the commit that owns it.

Usage: split_xfer.py <final-commit> [--prefix prod/xfer]
  <final-commit>: a commit whose tree is the finished transfer PR (round-2 head e7c52e04 + round-3 changes).
  result: <prefix>-1-islands-hostor (commits 1-2), <prefix>-2-unite (3-4), <prefix>-3-switch (5-6); prints the ids.

For each old commit c_i (origin/main..OLD) the new tree is tree(c_i) with every file that round 2 changed and that
belongs to a commit <= i (OWNER) replaced by its final version; the shared build lists (MERGED) get the round-2 change
by a 3-way merge instead. A file in STAGED has a hand-written interim version (staged/<n>/<path>) from commit n until its
owner. A changed file without an owner stops the script. Author dates are those of c_i; messages are messages/<i>.txt.
"""
import os, subprocess, sys, tempfile

REPO = '/opt/dlami/nvme/dfperf/repo'
HERE = os.path.dirname(os.path.abspath(__file__))
BASE, OLD = 'origin/main', 'prod/xfer-3-round2'
OWNER = {
    'src/memory/host_or.hpp': 2, 'src/memory/host_or.cpp': 2, 'test/cpp/memory/test_host_or.cpp': 2,
    'test/cpp/memory/test_host_or_ownership.cpp': 2,
    'src/memory/sirius_memory_reservation_manager.hpp': 2, 'src/memory/sirius_memory_reservation_manager.cpp': 2,
    'src/sirius_context.cpp': 2,
    'src/op/dynamic_filter/detail/union_transfer.hpp': 4, 'src/cuda/union_transfer.cu': 4,
    'test/cpp/operator/unite_test_utils.hpp': 4, 'test/cpp/operator/test_dynamic_filter_unite.cpp': 4,
    'test/cpp/operator/test_dynamic_filter_unite_fault.cpp': 4,
    'src/cuda/sirius_dynamic_bloom_filter.cu': 5, 'src/op/dynamic_filter/detail/accumulated_bloom_builder.hpp': 5,
    'src/op/dynamic_filter/dynamic_filter_publisher.cpp': 5,
    'test/cpp/operator/dynamic_filter_accumulation_test_utils.hpp': 5,
    'test/cpp/operator/test_dynamic_filter_union_transfer.cpp': 5,
    'test/cpp/operator/test_dynamic_filter_accumulation.cpp': 5,
    'test/cpp/operator/test_dynamic_filter_accumulation_fault.cpp': 5,
    'test/cpp/pipeline/test_in_task_publication.cpp': 5,
    'docs/super-sirius/dynamic-filters.md': 6, 'docs/super-sirius/multi-gpu-architecture.md': 6,
    'docs/super-sirius/memory-management.md': 2, 'docs/glossary.md': 6,
    'src/op/dynamic_filter/detail/union_plan.hpp': 3,
}
STAGED = {'docs/glossary.md': 1}  # file -> first commit that carries staged/<n>/<file> until the owner's final version
MERGED = {'cmake/sirius-test-sources.cmake': 2}  # file -> first commit that gets the round-2 change
BRANCH_AFTER = {2: '1-islands-hostor', 4: '2-unite', 6: '3-switch'}


def git(*args, data=None, env=None):
    r = subprocess.run(('git', '-C', REPO) + args, input=data, capture_output=True, env=env)
    if r.returncode != 0:
        sys.exit(f'git {" ".join(args)}: {r.stderr.decode()}')
    return r.stdout


def show(commit, path):
    r = subprocess.run(('git', '-C', REPO, 'cat-file', 'blob', f'{commit}:{path}'), capture_output=True)
    return r.stdout if r.returncode == 0 else None


def merge3(ours, base, theirs):
    with tempfile.TemporaryDirectory() as d:
        names = []
        for name, content in (('o', ours), ('b', base), ('t', theirs)):
            names.append(os.path.join(d, name))
            open(names[-1], 'wb').write(content)
        r = subprocess.run(['git', 'merge-file', '-p'] + names, capture_output=True)
        if r.returncode != 0:
            sys.exit('3-way merge conflict')
        return r.stdout


def main():
    final = sys.argv[1]
    prefix = sys.argv[sys.argv.index('--prefix') + 1] if '--prefix' in sys.argv else 'prod/xfer'
    old = git('rev-list', '--reverse', f'{BASE}..{OLD}').decode().split()
    assert len(old) == 6, old
    changed = git('diff', '--name-only', OLD, final).decode().split()
    unowned = [f for f in changed if f not in OWNER and f not in MERGED]
    if unowned:
        sys.exit(f'changed files without an owner: {unowned}')
    ident = git('log', '-1', '--format=%an%n%ae', 'pr2570').decode().split('\n')
    parent = git('rev-parse', BASE).decode().strip()
    for i, c in enumerate(old, start=1):
        with tempfile.TemporaryDirectory() as d:
            env = dict(os.environ, GIT_INDEX_FILE=os.path.join(d, 'index'))
            git('read-tree', c, env=env)
            for f in changed:
                first = OWNER.get(f) or MERGED[f]
                if first > i and STAGED.get(f, first) > i:
                    continue
                if first > i:
                    content = open(os.path.join(HERE, 'staged', str(STAGED[f]), f), 'rb').read()
                else:
                    content = show(final, f) if f in OWNER else merge3(show(c, f), show(OLD, f), show(final, f))
                if content is None:
                    git('update-index', '--force-remove', f, env=env)
                    continue
                mode = git('ls-tree', final, f).decode().split()[0]  # every changed file exists in the final tree
                blob = git('hash-object', '-w', '--stdin', data=content).decode().strip()
                git('update-index', '--add', '--cacheinfo', f'{mode},{blob},{f}', env=env)
            tree = git('write-tree', env=env).decode().strip()
        message_file = os.path.join(HERE, 'messages', f'{i}.txt')
        message = open(message_file, 'rb').read() if os.path.exists(message_file) else git('log', '-1', '--format=%B', c)
        env = dict(os.environ, GIT_AUTHOR_NAME=ident[0], GIT_AUTHOR_EMAIL=ident[1], GIT_COMMITTER_NAME=ident[0],
                   GIT_COMMITTER_EMAIL=ident[1], GIT_AUTHOR_DATE=git('log', '-1', '--format=%aI', c).decode().strip())
        parent = git('commit-tree', tree, '-p', parent, data=message.rstrip(b'\n') + b'\n', env=env).decode().strip()
        print(i, parent[:8], message.split(b'\n')[0].decode())
        if i in BRANCH_AFTER:
            git('branch', '-f', f'{prefix}-{BRANCH_AFTER[i]}', parent)
    if git('rev-parse', f'{parent}^{{tree}}') != git('rev-parse', f'{final}^{{tree}}'):
        sys.exit('the last tree differs from the final tree')
    print('head tree == final tree')


main()
