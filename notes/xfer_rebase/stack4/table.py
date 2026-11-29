#!/usr/bin/env python3
"""Per-commit table (markdown) from build_stack4.log and the walk results ($R/logs/s4walk.txt, last line per tree).
"diff" compares `git diff <parent> <commit>` of the stack3 and stack4 commit (git patch-id --stable)."""
import re, subprocess
R = '/opt/dlami/nvme/dfperf'
def git(*a, data=None):
    return subprocess.run(('git', '-C', f'{R}/repo') + a, input=data, capture_output=True, check=True).stdout
def patch_id(c):
    return git('patch-id', '--stable', data=git('diff', f'{c}~', c)).split()[0]
walk = {}
for line in open(f'{R}/logs/s4walk.txt'):
    m = re.match(r'(\d+) (\w+) tree=(\w+) rc=(\d+) \d+s test=(\w+) \[(.*?)\]', line)
    if m: walk[m.group(3)] = (m.group(4), m.group(5), m.group(6))
print('| # | commit (stack3 commit) | subject | build | diff vs stack3 commit; own tests | adapted first here |\n|---|---|---|---|---|---|')
for line in open(f'{R}/notes/xfer_rebase/build_stack4.log'):
    m = re.match(r'\s*(\d+) (\w+) -> (\w+) tree (\w+) \| (.*?) \| (.*)$', line)
    if not m: continue
    n, old, new, tree, subject, notes = m.groups()
    rc, trc, res = walk.get(tree, ('?', '?', ''))
    same = patch_id(old) == patch_id(new)
    tests = 'identical; build only' if same and trc == 'none' else \
            ('identical' if same else 'differs') + ('; build only (no code differs)' if trc == 'none' else f'; test rc={trc}: {res}')
    print(f'| {n} | {new} (old {old}) | {subject} | rc={rc} | {tests} | {notes} |')
