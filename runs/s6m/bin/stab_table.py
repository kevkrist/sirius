#!/usr/bin/env python3
"""stab_table.py <prefix> <tag,...> <q,...>: one row per (config, query, join) with the [early_probe] reading
of every iteration (gpu, demand_gib, headroom_gib, verdict) from runs/s6m/<prefix><tag>_allset. With the temporary
[early_probe_dbg] line present, also checks each reading against the build PARTITION's routing record."""
import sys, glob, re, collections
B = "/opt/dlami/nvme/dfperf/runs/s6m"
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).* gpu=(-?\d+) demand_gib=(-?[\d.]+) headroom_gib=(-?[\d.]+)")
dbg = re.compile(r"\[early_probe_dbg\] join (\d+) finished=(\w+) claimed=(\d+) routed=(\d+) routed_gib=\[ ([\d. ]*)\]")
prefix, tags, qs = sys.argv[1], sys.argv[2].split(","), sys.argv[3].split(",")
rows, notes, zero_bad, unstable = [], [], [], []
for tag in tags:
    for q in qs:
        ds = sorted(glob.glob(f"{B}/{prefix}{tag}_allset/tpch_*_q{q}"))
        if not ds:
            notes.append(f"{tag} q{q}: no run directory"); continue
        windows, cur = [], None
        for lf in sorted(glob.glob(f"{ds[-1]}/log_dir/*.log")):
            for l in open(lf, errors="replace"):
                if "[gpu_pool] GPU:0 QueryBegin" in l:
                    cur = {"ep": {}, "dbg": {}, "err": 0}; windows.append(cur); continue
                if cur is None: continue
                m = ep.search(l)
                if m: cur["ep"][int(m.group(1))] = m.groups()[1:]; continue
                m = dbg.search(l)
                if m: cur["dbg"][int(m.group(1))] = m.groups()[1:]; continue
                if "Error executing query" in l or "terminating query" in l: cur["err"] += 1
        its = [w for w in windows if w["ep"]]
        notes.append(f"{tag} q{q}: {len(its)} iterations with [early_probe] lines, GPU-query errors per iteration {[w['err'] for w in its]} ({ds[-1].split('/')[-1]})")
        for j in sorted({j for w in its for j in w["ep"]}):
            cells, demands = [], set()
            for w in its:
                if j not in w["ep"]: cells.append("-"); continue
                what, verdict, ev, gpu, dem, head = w["ep"][j]
                read = verdict in ("open", "memory_refused")
                if read: demands.add(dem)
                cells.append(f"{'A' if what == 'activated' else 'C'} {verdict} gpu={gpu} dem={dem} head={head}")
                if j in w["dbg"]:
                    fin, claimed, routed, gibs = w["dbg"][j]
                    total = sum(float(x) for x in gibs.split())
                    cells[-1] += f" [routed {total:.3f} c{claimed}/r{routed}]"
                    if what == "activated" and float(dem) == 0.0 and total > 0.0005:
                        zero_bad.append(f"{tag} q{q} j{j}")
            stable = "yes" if len(demands) <= 1 else "NO"
            if len(demands) > 1: unstable.append(f"{tag} q{q} j{j} {sorted(demands)}")
            rows.append(f"| {tag} | {q} | {j} | {stable} | " + " | ".join(cells) + " |")
n = max((r.count("|") - 6 for r in rows), default=5)
print("| cfg | q | join | demand same in all readings | " + " | ".join(f"iter {i+1}" for i in range(n)) + " |")
print("|" + "---|" * (4 + n))
print("\n".join(rows))
print("\nA = activated, C = closed; gpu/dem/head = deciding GPU id, its demand_gib, its headroom_gib (signed); gpu=-1 = Memory Admission never read.")
print("\n".join("- " + x for x in notes))
print(f"- joins whose demand differs between iterations: {unstable or 'none'}")
print(f"- activations with demand 0.000 although the build PARTITION routed bytes (needs the debug line): {zero_bad or 'none'}")
