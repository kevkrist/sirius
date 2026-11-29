#!/usr/bin/env python3
"""parse.py <label> [q...]: per query/iteration summary of [early_probe] and [r2_dbg] lines.
Iterations are split on '=== Pipeline Overview ==='."""
import sys, re, glob, os, json, collections
R='/opt/dlami/nvme/dfperf'
label=sys.argv[1]; qs=sys.argv[2:]
GIB=1<<30
ep=re.compile(r'\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+) filter_plan=(\w+) started_consumers=(\d+) pending_channels=(\d+) gpu=(-?\d+) demand_gib=([-\d.]+) headroom_gib=([-\d.]+)')
route=re.compile(r'\[r2_dbg\] route join (\d+) partition (\d+) placed_on (-?\d+) routed_bytes (\d+)')
reading=re.compile(r'\[r2_dbg\] reading join (\d+) gpu (\d+) used (\d+) stop (\d+) capacity (\d+) demand (\d+)')
build=re.compile(r'\[r2_dbg\] build join (\d+) partition (\d+) gpu (-?\d+) placed_on (-?\d+) build_decoded_bytes (\d+) build_rows (\d+) kind (\w+) join_type (\w+) stream_alloc_before (\d+) stream_alloc_after (\d+) stream_peak_before (\d+) stream_peak_after (\d+) gpu_total_before (\d+) gpu_total_after (\d+)')
unrouted=re.compile(r'\[r2_dbg\] unrouted join (\d+) claimed (\d+) routed (\d+)')
out=[]
dirs=sorted(glob.glob(f'{R}/runs/s6r2/{label}/tpch_*_q*'), key=lambda d:int(d.rsplit('_q',1)[1]))
for d in dirs:
    q=d.rsplit('_q',1)[1]
    if qs and q not in qs: continue
    for f in glob.glob(d+'/log_dir/sirius_*.log'):
        its=[]; cur=None
        for line in open(f, errors='replace'):
            if '=== Pipeline Overview ===' in line:
                cur=dict(ep=[],route=[],reading=[],build=[],unrouted=[],fail=0,resched=0); its.append(cur); continue
            if cur is None: continue
            m=ep.search(line)
            if m: cur['ep'].append(dict(join=int(m[1]),state=m[2],verdict=m[3],ev=int(m[4]),fp=m[5],gpu=int(m[8]),dem=float(m[9]),head=float(m[10]))); continue
            m=route.search(line)
            if m: cur['route'].append(tuple(map(int,m.groups()))); continue
            m=reading.search(line)
            if m: cur['reading'].append(tuple(map(int,m.groups()))); continue
            m=build.search(line)
            if m:
                g=m.groups(); cur['build'].append(dict(join=int(g[0]),part=int(g[1]),gpu=int(g[2]),placed=int(g[3]),B=int(g[4]),rows=int(g[5]),kind=g[6],jt=g[7],a0=int(g[8]),a1=int(g[9]),p0=int(g[10]),p1=int(g[11]),t0=int(g[12]),t1=int(g[13]))); continue
            m=unrouted.search(line)
            if m: cur['unrouted'].append(tuple(map(int,m.groups()))); continue
            if 'falling back to DuckDB CPU' in line or 'Error executing query' in line: cur['fail']+=1
            if 'rescheduling task' in line: cur['resched']+=1
        out.append((q,its))
for q,its in out:
    for i,it in enumerate(its):
        print(f'q{q} it{i+1}: fail={it["fail"]} resched={it["resched"]} ep_lines={len(it["ep"])} unrouted_seen={sorted(set(it["unrouted"]))[:3]}')
        routes=collections.defaultdict(dict)
        for j,p,g,b in it['route']: routes[j][p]=(g,b)
        builds=collections.defaultdict(dict)
        for b in it['build']: builds[b['join']][b['part']]=b
        for e in it['ep']:
            j=e['join']
            s=f'  j{j} {e["state"]} {e["verdict"]} ev={e["ev"]} gpu={e["gpu"]} dem={e["dem"]:.3f} head={e["head"]:.3f}'
            if j in routes: s+=' routed_gib=['+' '.join(f'{p}->g{g}:{b/GIB:.3f}' for p,(g,b) in sorted(routes[j].items()))+']'
            print(s)
        for j in sorted(builds):
            for p,b in sorted(builds[j].items()):
                r=routes.get(j,{}).get(p)
                ht=b['a1']-b['a0']; pk=max(b['p1']-b['a0'],ht)
                need=b['B']+pk
                s=f'  build j{j} p{p} on g{b["gpu"]} (placed g{b["placed"]}) {b["jt"]}/{b["kind"]} rows={b["rows"]} B={b["B"]/GIB:.3f} GiB ({b["B"]/max(b["rows"],1):.1f} B/row) table_kept={ht/GIB:.3f} ({ht/max(b["rows"],1):.1f} B/row) peak_over_before={pk/GIB:.3f} need=B+peak={need/GIB:.3f} = {need/max(b["B"],1):.2f}xB'
                if r: s+=f' | routed={r[1]/GIB:.3f} on g{r[0]} charge={3*r[1]/GIB:.3f} ({"UNDER" if need>3*r[1] else "over"} by {abs(3*r[1]-need)/GIB:.3f}; routed/B={r[1]/max(b["B"],1):.3f}; gpu_match={r[0]==b["gpu"]})'
                print(s)
