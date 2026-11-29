#!/usr/bin/env python3
"""ptable.py <prefix> <tag,...> <q,...>: pressure runs of runs/s6r3/<prefix><tag>_{allset,off}. Per (config, query,
join): the [early_probe] reading of every iteration of the all_joins arm (verdict, gpu, demand_gib/headroom_gib), whether
the demand of each deciding GPU is the same in every iteration, the result md5 of both arms, and each process's rc."""
import sys, glob, re, hashlib, collections
B = "/opt/dlami/nvme/dfperf/runs/s6r3"
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).* gpu=(-?\d+) demand_gib=(-?[\d.]+) headroom_gib=(-?[\d.]+)")
prefix, tags, qs = sys.argv[1], sys.argv[2].split(","), sys.argv[3].split(",")
def md5(arm, tag, q):
    out = set()
    for f in glob.glob(f"{B}/{prefix}{tag}_{arm}/tpch_*_q{q}/sirius/q{q}/result.txt"):
        out.add(hashlib.md5(open(f, "rb").read()).hexdigest()[:8])
    return out
def rc(arm, tag, q):
    try: return [l.split("rc=")[1].split()[0] for l in open(f"{B}/{prefix}{tag}_{arm}/status.txt") if f" q={q} " in l]
    except FileNotFoundError: return ["missing"]
print("| cfg | q | join | iterations: verdict gpu demand/headroom GiB | demand per GPU stable | GPU query failed (per iteration) |")
print("|---|---|---|---|---|---|")
notes = []
for tag in tags:
    for q in qs:
        ds = sorted(glob.glob(f"{B}/{prefix}{tag}_allset/tpch_*_q{q}"))
        a, o = md5("allset", tag, q), md5("off", tag, q)
        notes.append(f"{tag} q{q}: rc allset {rc('allset', tag, q)} off {rc('off', tag, q)}; result all_joins {sorted(a)} off {sorted(o)} -> {'EQUAL' if a == o and len(a) == 1 else 'DIFFERENT'}")
        if not ds: continue
        windows, cur = [], None
        for lf in sorted(glob.glob(f"{ds[-1]}/log_dir/*.log")):
            for l in open(lf, errors="replace"):
                if "[gpu_pool] GPU:0 QueryBegin" in l:
                    cur = {"ep": {}, "err": 0}; windows.append(cur); continue
                if cur is None: continue
                m = ep.search(l)
                if m: cur["ep"][int(m.group(1))] = m.groups()[1:]; continue
                if "Error executing query" in l: cur["err"] += 1
        its = [w for w in windows if w["ep"] or w["err"]]
        errs = "/".join(str(w["err"]) for w in its)
        for j in sorted({j for w in its for j in w["ep"]}):
            cells, per_gpu = [], collections.defaultdict(set)
            for w in its:
                if j not in w["ep"]: cells.append("-"); continue
                state, verdict, ev, gpu, dem, head = w["ep"][j]
                short = "A" if state == "activated" else ("R" if verdict == "memory_refused" else f"C:{verdict}")
                cells.append(f"{short} g{gpu} {dem}/{head}")
                if gpu != "-1": per_gpu[gpu].add(dem)
            stable = all(len(v) == 1 for v in per_gpu.values())
            print(f"| {tag} | {q} | {j} | {' ; '.join(cells)} | {'yes' if stable else 'NO ' + str(dict(per_gpu))} | {errs} |")
        if not any(w["ep"] for w in its): print(f"| {tag} | {q} | - | no [early_probe] line | - | {errs} |")
print(); print("\n".join(notes))
