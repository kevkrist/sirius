#!/usr/bin/env python3
"""pressure.py <tag> : memory-pressure TEST runs (separate small-memory config, no benchmark claim): per query, base vs all:
rc, runtimes, result md5 equality, [early_probe] outcomes of the last window, retry / reschedule / downgrade evidence."""
import sys, glob, re, hashlib, csv, collections, os
B = "/opt/dlami/nvme/dfperf/runs/s6"; tag = sys.argv[1]
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).*demand_gib=([\d.]+) headroom_gib=([\d.]+)")
pat = {"reschedule": re.compile(r"reschedul", re.I), "oom": re.compile(r"out of memory|\bOOM\b|bad_alloc", re.I),
       "downgrade": re.compile(r"downgrad(ed|ing) |request_downgrade|\[downgrade", re.I), "error": re.compile(r"\[error\]|\[critical\]")}
print("| q | arm | rc | iterations s | result | early probe (last window) | reschedule / oom / downgrade / error lines |")
print("|---|---|---|---|---|---|---|")
qs = sorted({int(re.search(r"_q(\d+)$", d).group(1)) for d in glob.glob(f"{B}/{tag}_*1/tpch_*_q*")})
for q in qs:
    md = {}
    for arm in ("base", "all"):
        d = sorted(glob.glob(f"{B}/{tag}_{arm}1/tpch_*_q{q}"))
        if not d: continue
        d = d[-1]; rc = "?"
        for l in open(f"{B}/{tag}_{arm}1/status.txt"):
            if f" q={q} " in l: rc = l.split("rc=")[1].split()[0]
        t = [f"{float(r['runtime_s']):.2f}" for r in csv.DictReader(open(f"{d}/csv/runtimes.csv")) if r["query"] != "TOTAL"] if os.path.exists(f"{d}/csv/runtimes.csv") else []
        rf = f"{d}/sirius/q{q}/result.txt"; md[arm] = hashlib.md5(open(rf, "rb").read()).hexdigest()[:8] if os.path.exists(rf) else "none"
        logs = sorted(glob.glob(f"{d}/log_dir/*.log")); cnt = collections.Counter(); last = []
        if logs:
            win = []
            for l in open(logs[-1], errors="replace"):
                if "[window] begin" in l: win = []
                m = ep.search(l)
                if m: win.append(m.groups())
                elif "headroom" not in l and "Bloom" not in l:
                    for k, p in pat.items():
                        if p.search(l): cnt[k] += 1
            last = win
        e = " ".join(f"j{j}:{'A' if w == 'activated' else 'C'}({v},dem {dm},head {h})" for j, w, v, ev, dm, h in last) or "-"
        print(f"| {q} | {arm} | {rc} | {' '.join(t)} | {md[arm]} | {e} | {cnt['reschedule']} / {cnt['oom']} / {cnt['downgrade']} / {cnt['error']} |")
    if len(md) == 2: print(f"| {q} | | | | {'SAME' if md['base'] == md['all'] and md['base'] != 'none' else 'DIFF'} | | |")
