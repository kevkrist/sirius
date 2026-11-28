#!/usr/bin/env python3
"""identity.py: md5 of result.txt per query over every process of every block; pairs main/xfer and ctl/stack (q11: lines sorted)."""
import glob, hashlib, re, collections
B = "/opt/dlami/nvme/dfperf/runs/review_xfer"; h = collections.defaultdict(lambda: collections.defaultdict(set)); n = collections.Counter()
for f in glob.glob(f"{B}/*_*[AB]/tpch_*_q*/sirius/q*/result.txt"):
    arm = re.search(r"/[a-z0-9]+_([a-z]+)[AB]/tpch", f).group(1); q = int(re.search(r"_q(\d+)/sirius", f).group(1))
    d = open(f, "rb").read()
    if q == 11: d = b"\n".join(sorted(d.split(b"\n")))
    h[q][arm].add(hashlib.md5(d).hexdigest()); n[(q, arm)] += 1
bad = 0
for q in sorted(h):
    a = h[q]; p1 = a["main"] | a["xfer"]; p2 = a["ctl"] | a["stack"]; allv = p1 | p2
    ok1, ok2 = len(p1) == 1 and a["main"] and a["xfer"], len(p2) == 1 and a["ctl"] and a["stack"]
    bad += (not ok1) + (not ok2)
    print(f"q{q}: processes main/xfer/ctl/stack = {n[(q,'main')]}/{n[(q,'xfer')]}/{n[(q,'ctl')]}/{n[(q,'stack')]}  main=xfer {'yes' if ok1 else 'NO'}  ctl=stack {'yes' if ok2 else 'NO'}  all four {'same' if len(allv) == 1 else 'differ'}")
print("queries:", len(h), "pair mismatches:", bad)
