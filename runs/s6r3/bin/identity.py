#!/usr/bin/env python3
"""identity.py: per query, the md5 of result.txt (q11 sorted) in every process of every arm of runs/s6r3
(s1_{allset,off,main,all}[12], id_base1). Identical means one md5 over all processes."""
import glob, hashlib, re, collections
B = "/opt/dlami/nvme/dfperf/runs/s6r3"
arms = collections.OrderedDict([("main", "s1_main[0-9]"), ("base", "id_base[0-9]"), ("off", "s1_off[0-9]"), ("all_joins (SET)", "s1_allset[0-9]"), ("default", "s1_all[0-9]")])
print("| q | " + " | ".join(arms) + " | distinct results |"); print("|---|" + "---|" * (len(arms) + 1))
bad = 0; total = 0
for q in range(1, 23):
    cells, allm = [], set()
    for arm, pat in arms.items():
        s = set(); n = 0
        for f in glob.glob(f"{B}/{pat}/tpch_*_q{q}/sirius/q{q}/result.txt"):
            data = open(f, "rb").read(); n += 1
            if q == 11: data = b"\n".join(sorted(data.split(b"\n")))
            s.add(hashlib.md5(data).hexdigest()[:8])
        cells.append(f"{n} proc: {' '.join(sorted(s)) or 'MISSING'}"); allm |= s
        if n == 0: allm.add("MISSING-" + arm)
    total += 1; bad += len(allm) != 1
    print(f"| {q} | " + " | ".join(cells) + f" | {len(allm)} |")
print(f"\nqueries identical across all arms: {total - bad} / {total}")
