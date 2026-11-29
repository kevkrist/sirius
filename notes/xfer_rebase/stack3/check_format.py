#!/usr/bin/env python3
"""clang-format (the pre-commit hook's 20.1.4, repo .clang-format) on every C++ / CUDA file whose content differs
between the n-th commit of the old stack (X'..prod/stack2-2570-on-xfer) and of the new one (<xfer>..<head>).
Usage: check_format.py <xfer ref> <new 2570 head>.  Prints one line per unclean (commit, file); "old too" = the
stack2 blob at that commit is unclean as well (pre-existing in the stack)."""
import subprocess, sys
REPO = '/opt/dlami/nvme/dfperf/repo'
CF = '/home/ubuntu/.cache/pre-commit/repooy_579pg/py_env-python3.14/bin/clang-format'
def git(*a):
    return subprocess.run(('git', '-C', REPO) + a, capture_output=True, text=True, check=True).stdout
cache = {}
def clean(blob, path):
    if blob not in cache:
        s = git('cat-file', 'blob', blob)
        cache[blob] = subprocess.run([CF, '-style=file', f'--assume-filename={REPO}/{path}'], input=s, capture_output=True, text=True, check=True).stdout == s
    return cache[blob]
old = git('rev-list', '--reverse', 'prod/xfer-main-round1..prod/stack2-2570-on-xfer').split()
new = git('rev-list', '--reverse', f'{sys.argv[1]}..{sys.argv[2]}').split()
assert len(old) == len(new) == 25
checked = bad = 0
for n, (o, c) in enumerate(zip(old, new), 1):
    for line in git('diff', '--raw', '--no-abbrev', o, c).splitlines():
        meta, path = line.split('\t')
        ob, nb = meta.split()[2:4]
        if not path.endswith(('.cpp', '.hpp', '.cu', '.cuh', '.h')) or set(nb) == {'0'}:
            continue
        checked += 1
        if not clean(nb, path):
            bad += 1
            print(n, path, 'UNCLEAN', '(old too)' if set(ob) != {'0'} and not clean(ob, path) else '(new)')
print(f'{checked} (commit, file) pairs checked, {len(cache)} blobs, {bad} unclean')
