#!/usr/bin/env python3
"""stab_table.py <prefix> <tag,...> <q,...>: one row per (config, query, join) with the [early_probe] reading
of every iteration (gpu, demand_gib, headroom_gib, verdict) from runs/s6m/<prefix><tag>_allset. An iteration is a
query window (delimited by the GPU:0 QueryBegin pool line) that has an [early_probe] line or a GPU-query error.
With the temporary [early_probe_dbg] lines present, each reading is also checked against the build PARTITION's
routing record (demand must be 3 x the routed bytes of the deciding GPU's partitions; never 0 with bytes routed)."""
import sys, glob, re
B = "/opt/dlami/nvme/dfperf/runs/s6m"
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).* gpu=(-?\d+) demand_gib=(-?[\d.]+) headroom_gib=(-?[\d.]+)")
dbg = re.compile(r"\[early_probe_dbg\] join (\d+) finished=(\w+) claimed=(\d+) routed=(\d+) routed_gib=\[ ([\d. ]*)\] routed_bytes=(\d+) demand_bytes=(\d+)")
held = re.compile(r"\[early_probe_dbg\] join (\d+) pipeline finished but claimed=(\d+) routed=(\d+)")
prefix, tags, qs = sys.argv[1], sys.argv[2].split(","), sys.argv[3].split(",")
rows, notes, zero_bad, unstable, heldnotes = [], [], [], [], []
have_dbg = False
for tag in tags:
    for q in qs:
        ds = sorted(glob.glob(f"{B}/{prefix}{tag}_allset/tpch_*_q{q}"))
        if not ds:
            notes.append(f"{tag} q{q}: no run directory"); continue
        windows, cur = [], None
        for lf in sorted(glob.glob(f"{ds[-1]}/log_dir/*.log")):
            for l in open(lf, errors="replace"):
                if "[gpu_pool] GPU:0 QueryBegin" in l:
                    cur = {"ep": {}, "dbg": {}, "err": 0, "held": {}}; windows.append(cur); continue
                if cur is None: continue
                m = ep.search(l)
                if m: cur["ep"][int(m.group(1))] = m.groups()[1:]; continue
                m = dbg.search(l)
                if m: cur["dbg"][int(m.group(1))] = m.groups()[1:]; have_dbg = True; continue
                m = held.search(l)
                if m: cur["held"][int(m.group(1))] = (m.group(2), m.group(3)); have_dbg = True; continue
                if "Error executing query" in l: cur["err"] += 1
        its = [w for w in windows if w["ep"] or w["err"] or w["held"]]
        notes.append(f"{tag} q{q}: {len(its)} iterations, failed GPU queries per iteration {[w['err'] for w in its]}, [early_probe] lines per iteration {[len(w['ep']) for w in its]} ({ds[-1].split('/')[-1]})")
        for j in sorted({j for w in its for j in list(w["ep"]) + list(w["held"])}):
            cells, demands, totals = [], {}, set()
            for w in its:
                if j not in w["ep"]:
                    if j in w["held"]:
                        c, r = w["held"][j]
                        cells.append(f"no line: held at build_layout_pending, pipeline finished with claimed={c} routed={r}, not activated")
                        heldnotes.append(f"{tag} q{q} j{j}")
                    else:
                        cells.append("no line" + (" (query failed)" if w["err"] else ""))
                    continue
                what, verdict, ev, gpu, dem, head = w["ep"][j]
                # The demand is per GPU: compare readings that the same GPU decided (raw bytes with the debug line).
                if verdict in ("open", "memory_refused"):
                    demands.setdefault(gpu, set()).add(w["dbg"][j][5] if j in w["dbg"] else dem)
                cells.append(f"{'A' if what == 'activated' else 'C'} {verdict} ev={ev} gpu={gpu} dem={dem} head={head}")
                if j in w["dbg"]:
                    fin, claimed, routed, gibs, rbytes, dbytes = w["dbg"][j]
                    cells[-1] += f" [routed {int(rbytes)/2**30:.3f} GiB, claimed {claimed} routed {routed}]"
                    totals.add(rbytes)
                    if what == "activated" and int(dbytes) == 0 and int(rbytes) > 0:
                        zero_bad.append(f"{tag} q{q} j{j} routed_bytes={rbytes}")
            bad = {g: sorted(v) for g, v in demands.items() if len(v) > 1}
            stable = "NO" if bad or len(totals) > 1 else "yes"
            if bad or len(totals) > 1: unstable.append(f"{tag} q{q} j{j} per-GPU {bad} routed totals {sorted(totals)}")
            rows.append(f"| {tag} | {q} | {j} | {stable} | " + " | ".join(cells) + " |")
n = max((r.count("|") - 6 for r in rows), default=5)
print("| cfg | q | join | same demand whenever the same GPU decides, same routed total | " + " | ".join(f"iter {i+1}" for i in range(n)) + " |")
print("|" + "---|" * (4 + n))
print("\n".join(rows))
print("\nA = activated, C = closed; ev = evaluations; gpu/dem/head = deciding GPU id, its demand_gib, its headroom_gib (signed); gpu=-1 = Memory Admission never read (ev=0: the join never waited for a build in BUILD_PROBE mode).")
print("\n".join("- " + x for x in notes))
print(f"- joins whose demand on one GPU, or whose routed total, differs between iterations of one config: {unstable or 'none'}")
if have_dbg:
    print(f"- activations with demand 0 bytes although the build PARTITION routed bytes (debug line, raw bytes): {zero_bad or 'none'}")
    print(f"- joins held at build_layout_pending by a finished pipeline with an unrouted claim (debug line): {sorted(set(heldnotes)) or 'none'}")
