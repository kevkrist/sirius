#!/usr/bin/env python3
"""agentB: b_table.py <tag...> : per (config,q,arm): hot runtimes (iter>=2) + median, md5, early_probe of last window (all verdicts over process), log-line counts, peak GPU pool GiB."""
import sys, glob, re, hashlib, csv, collections, os, statistics
B = "/opt/dlami/nvme/dfperf/runs/s6r"
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).*demand_gib=([\d.]+) headroom_gib=([\d.]+)")
pat = {"resched": re.compile(r"reschedul", re.I), "oom": re.compile(r"out of memory|\bOOM\b|bad_alloc", re.I),
       "downgr": re.compile(r"downgrad(ed|ing) |request_downgrade|\[downgrade", re.I), "err": re.compile(r"\[error\]|\[critical\]")}
pk = re.compile(r"gpu_pool\] GPU:(\d).*QueryEnd.*peak=(\d+)")
print("| cfg | q | arm | hot iters s | median | md5 | verdicts (all windows) | last window | resched/oom/downgr/err | peak GPU GiB |")
print("|---|---|---|---|---|---|---|---|---|---|")
for tag in sys.argv[1:]:
    qs = sorted({int(re.search(r"_q(\d+)$", d).group(1)) for d in glob.glob(f"{B}/b{tag}_*/tpch_*_q*")})
    for q in qs:
        for arm in ("off", "allset"):
            ds = sorted(glob.glob(f"{B}/b{tag}_{arm}/tpch_*_q{q}"))
            if not ds: continue
            d = ds[-1]
            rt = f"{d}/csv/runtimes.csv"
            t = [float(r['runtime_s']) for r in csv.DictReader(open(rt)) if r["query"] != "TOTAL"] if os.path.exists(rt) else []
            hot = t[1:]
            rf = f"{d}/sirius/q{q}/result.txt"; md = hashlib.md5(open(rf, "rb").read()).hexdigest()[:8] if os.path.exists(rf) else "none"
            cnt = collections.Counter(); verd = collections.Counter(); win = []; peak = {}
            for lf in sorted(glob.glob(f"{d}/log_dir/*.log")):
                for l in open(lf, errors="replace"):
                    if "QueryBegin" in l and "GPU:0" in l: win = []
                    m = ep.search(l)
                    if m: win.append(m.groups()); verd[m.group(3)] += 1; continue
                    m = pk.search(l)
                    if m: peak[m.group(1)] = max(peak.get(m.group(1), 0), int(m.group(2))); continue
                    if "Bloom" in l: continue
                    for k, p in pat.items():
                        if p.search(l): cnt[k] += 1
            e = " ".join(f"j{j}:{'A' if w == 'activated' else 'C'}({v},ev {ev},dem {dm},head {h})" for j, w, v, ev, dm, h in win) or "-"
            med = f"{statistics.median(hot):.2f}" if hot else "?"
            print(f"| {tag} | {q} | {arm} | {' '.join(f'{x:.2f}' for x in hot)} | {med} | {md} | {dict(verd)} | {e} | {cnt['resched']}/{cnt['oom']}/{cnt['downgr']}/{cnt['err']} | {max(peak.values())/2**30 if peak else 0:.1f} |")
