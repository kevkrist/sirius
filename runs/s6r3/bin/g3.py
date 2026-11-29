#!/usr/bin/env python3
"""g3.py <label dir> [<label dir> ...]: gate G3 from the INFO logs of timing processes.
Per query and per execution window (iteration): [early_probe] lines. A join is 'held' when it was closed after at least
one evaluation (it waited for its build in BUILD_PROBE mode and Ordinary Probe Activation got there first); a join closed
with evaluations=0 never waited for a build in BUILD_PROBE mode (STANDARD / MIXED mode, empty build)."""
import sys, re, glob, collections, os
line_re = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+) filter_plan=(\w+) started_consumers=(\d+) pending_channels=(\d+) gpu=-?\d+ demand_gib=([\d.]+) headroom_gib=(-?[\d.]+)")
bad_re = re.compile(r"out of memory|\bOOM\b|oom_reschedule|exceeded \d+ retries|\bdowngrad(e|ing) (request|of)|execution fallback|fallback to DuckDB|falling back|\[error\]|\[critical\]", re.I)
tot = collections.Counter(); joins = set(); rows = []
for d in sys.argv[1:]:
    for qd in sorted(glob.glob(f"{d}/tpch_*_q*"), key=lambda x: int(re.search(r"_q(\d+)$", x).group(1))):
        q = int(re.search(r"_q(\d+)$", qd).group(1))
        logs = sorted(glob.glob(f"{qd}/log_dir/*.log"))
        if not logs: continue
        lines = open(logs[-1], errors="replace").read().split("\n")
        win = -1; per = collections.defaultdict(collections.Counter); mind = 1e18; maxdem = 0.0; minhead = 1e18; bad = 0
        for l in lines:
            if "[window] begin" in l: win += 1
            if bad_re.search(l) and "fallback node=" not in l and "downgrade_" not in l and "[early_probe]" not in l: bad += 1
            m = line_re.search(l)
            if not m: continue
            j, what, verdict, ev, plan, started, pending, dem, head = m.groups()
            ev = int(ev)
            if what == "activated":
                per[win]["activated"] += 1; per[win]["activated_plan" if plan == "true" else "activated_noplan"] += 1
                maxdem = max(maxdem, float(dem)); minhead = min(minhead, float(head)); joins.add((q, j))
                if int(pending): per[win]["activated_with_pending"] += 1
            elif ev == 0: per[win]["closed_never_waited"] += 1
            elif verdict == "memory_refused": per[win]["memory_refused"] += 1
            else: per[win]["held_" + verdict] += 1
        hot = [per[w] for w in sorted(per) if w >= 1] or [collections.Counter()]
        keys = sorted({k for c in hot for k in c})
        desc = " ".join(f"{k}={'/'.join(str(c[k]) for c in hot)}" for k in keys)
        for c in hot: tot.update(c)
        rows.append(f"| {q} | {os.path.basename(d)} | {len(hot)} | {desc or '-'} | {maxdem:.2f} | {minhead if minhead < 1e17 else 0:.2f} | {bad} |")
print("| q | label | hot windows | per hot window: counts | max demand GiB | min headroom GiB | suspicious log lines |")
print("|---|---|---|---|---|---|---|")
print("\n".join(rows))
print("totals over hot windows:", dict(tot)); print("distinct (query, join) activated:", len(joins))
