#!/usr/bin/env python3
"""Per-commit table (markdown) from build_stack2.log and the walk results ($R/logs/s2walk.txt, last result per n).
An adaptation is listed at the first commit that carries it (later commits carry it unchanged)."""
import re, sys
R = '/opt/dlami/nvme/dfperf'
rc = {}
for line in open(f'{R}/logs/s2walk.txt'):
    m = re.match(r'(\d+) (\w+) (rc=\d+) (\d+s)', line)
    if m: rc[m.group(2)] = m.group(3)
seen, k = set(), 0
print('| # | commit | subject | build | adaptation first folded here |\n|---|---|---|---|---|')
for line in open(f'{R}/notes/xfer_rebase/build_stack2.log'):
    m = re.match(r'\s*(\d+) (\w+) -> (\w+) \| (.*?) \| (.*)$', line)
    if not m: continue
    k += 1
    notes = [re.sub(r' \((identical base|clean merge)\)', '', x) for x in m.group(5).split('; ') if x != '-']
    new = [x for x in notes if x not in seen]
    seen = set(notes)
    print(f'| {k} | {m.group(3)} (old {m.group(2)}) | {m.group(4)} | {rc.get(m.group(3), "?")} | {"; ".join(new) or "-"} |')
