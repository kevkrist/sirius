#!/usr/bin/env python3
"""Per-commit table (markdown) from build_stack3.log and the walk results ($R/logs/s3walk.txt, last result per tree).
Builds are matched by tree id, so they stay valid when the same trees are re-parented on another X'' commit.
An adaptation is listed at the first commit that carries it (later commits carry it unchanged)."""
import re
R = '/opt/dlami/nvme/dfperf'
rc = {}
for line in open(f'{R}/logs/s3walk.txt'):
    m = re.match(r'(\d+) (\w+) tree=(\w+) (rc=\d+) (\d+s) fmt=(\w+)', line)
    if m: rc[m.group(3)] = f'{m.group(4)}, format {m.group(6)}'
seen, k = set(), 0
print('| # | commit (stack2 commit) | subject | build, clang-format of adapted files | adapted first here |\n|---|---|---|---|---|')
for line in open(f'{R}/notes/xfer_rebase/build_stack3.log'):
    m = re.match(r'\s*(\d+) (\w+) -> (\w+) tree (\w+) \| (.*?) \| (.*)$', line)
    if not m: continue
    k += 1
    notes = [x for x in m.group(6).split('; ') if x != '-']
    new = [x for x in notes if x not in seen]
    seen = set(notes)
    print(f'| {k} | {m.group(3)} (old {m.group(2)}) | {m.group(5)} | {rc.get(m.group(4), "?")} | {"; ".join(new) or "-"} |')
