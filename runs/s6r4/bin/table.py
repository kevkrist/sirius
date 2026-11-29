#!/usr/bin/env python3
"""table.py <base arm> <arm> <tag> [<tag> ...]: per query median of the pooled hot iterations (iteration >= 2) of every
process of each arm, delta arm - base, per-process medians, spread, md5 agreement of result.txt (q11 sorted)."""
import csv, glob, statistics as st, sys, re, hashlib, os
B = "/opt/dlami/nvme/dfperf/runs/s6r4"; A, Bn = sys.argv[1], sys.argv[2]; tags = sys.argv[3:]
def procs(arm, q):
    out = []
    for tag in tags:
        for d in sorted(glob.glob(f"{B}/{tag}_{arm}[0-9]/tpch_*_q{q}")):
            f = f"{d}/csv/runtimes.csv"
            if not os.path.exists(f): continue
            t = [float(r["runtime_s"]) * 1000 for r in csv.DictReader(open(f)) if r["query"] != "TOTAL" and int(r["iteration"]) >= 2]
            if t: out.append((t, d))
    return out
def md5s(arm, q):
    s = set()
    for tag in tags:
        for f in glob.glob(f"{B}/{tag}_{arm}[0-9]/tpch_*_q{q}/sirius/q{q}/result.txt"):
            data = open(f, "rb").read()
            if q == 11: data = b"\n".join(sorted(data.split(b"\n")))
            s.add(hashlib.md5(data).hexdigest())
    return s
qs = sorted({int(re.search(r"_q(\d+)$", d).group(1)) for tag in tags for d in glob.glob(f"{B}/{tag}_{Bn}[0-9]/tpch_*_q*")})
print(f"| q | n {A}/{Bn} | {A} | {Bn} | delta | % | process medians {A} / {Bn} | spread {A} / {Bn} | result | gate |")
print("|---|---|---|---|---|---|---|---|---|---|")
tt = tp = 0.0; worst = []
for q in qs:
    m = {}; pm = {}; sp = {}; n = {}
    for a in (A, Bn):
        p = procs(a, q); pooled = [x for t, _ in p for x in t]; n[a] = len(pooled)
        if not pooled: break
        m[a] = st.median(pooled); pm[a] = " ".join(f"{st.median(t):.0f}" for t, _ in p); sp[a] = max(pooled) - min(pooled)
    if len(m) < 2: continue
    tt += m[A]; tp += m[Bn]; d = m[Bn] - m[A]
    lim = max(0.03 * m[A], 10.0); bad = d > lim
    if bad: worst.append(q)
    same = md5s(A, q) | md5s(Bn, q)
    print(f"| {q} | {n[A]}/{n[Bn]} | {m[A]:.1f} | {m[Bn]:.1f} | {d:+.1f} | {100*d/m[A]:+.1f} | {pm[A]} / {pm[Bn]} | {sp[A]:.0f} / {sp[Bn]:.0f} | {'same' if len(same) == 1 else 'DIFF %d' % len(same)} | {'WORSE' if bad else 'ok'} |")
print(f"| sum | | {tt:.0f} | {tp:.0f} | {tp-tt:+.0f} | {100*(tp-tt)/tt if tt else 0:+.2f} | | | | {'worse: ' + str(worst) if worst else 'none worse'} |")
