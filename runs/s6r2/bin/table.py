#!/usr/bin/env python3
"""table.py <label> [--it N]: one line per (query, join) of iteration N (default last): verdict, routed bytes,
measured build need vs the 3x charge, placement check. Uses parse.py's regexes."""
import sys, re, glob, collections, importlib.util
R='/opt/dlami/nvme/dfperf'
src=open(f'{R}/runs/s6r2/bin/parse.py').read().split("out=[]")[0]
argv=sys.argv; sys.argv=['x','x']; exec(src); sys.argv=argv
label=sys.argv[1]; it_sel=int(sys.argv[sys.argv.index('--it')+1]) if '--it' in sys.argv else -1
dirs=sorted(glob.glob(f'{R}/runs/s6r2/{label}/tpch_*_q*'), key=lambda d:int(re.sub(r'\D.*','',d.rsplit('_q',1)[1])))
print('| q | join | type/table | verdict | ev | parts | rows/part | B/row | routed GiB/GPU (max) | charge 3B | measured need (B + table) | need/B | charge - need | routed==build bytes | placed GPU == build GPU | used+demand vs stop (worst GPU) |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
tot=collections.Counter()
for d in dirs:
    q=d.rsplit('_q',1)[1]
    for f in glob.glob(d+'/log_dir/sirius_*.log'):
        its=[]; cur=None
        for line in open(f, errors='replace'):
            if '=== Pipeline Overview ===' in line:
                cur=dict(ep=[],route=[],reading=[],build=[],unrouted=[],fail=0); its.append(cur); continue
            if cur is None: continue
            m=ep.search(line)
            if m: cur['ep'].append(dict(join=int(m[1]),state=m[2],verdict=m[3],ev=int(m[4]),gpu=int(m[8]),dem=float(m[9]),head=float(m[10]))); continue
            m=route.search(line)
            if m: cur['route'].append(tuple(map(int,m.groups()))); continue
            m=reading.search(line)
            if m: cur['reading'].append(tuple(map(int,m.groups()))); continue
            m=build.search(line)
            if m:
                g=m.groups(); cur['build'].append(dict(join=int(g[0]),part=int(g[1]),gpu=int(g[2]),placed=int(g[3]),B=int(g[4]),rows=int(g[5]),kind=g[6],jt=g[7],a0=int(g[8]),a1=int(g[9]),p0=int(g[10]),p1=int(g[11]))); continue
            m=unrouted.search(line)
            if m: cur['unrouted'].append(tuple(map(int,m.groups()))); continue
            if 'falling back to DuckDB CPU' in line: cur['fail']+=1
        if not its: print(f'| {q} | (no GPU iteration found) |'); continue
        it=its[it_sel]
        tot['iters']+=1; tot['fail']+=it['fail']
        if it['unrouted']: tot['unrouted']+=1
        for e in it['ep']:
            j=e['join']; tot[e['state']+' '+e['verdict']]+=1
            rt={p:(g,b) for (jj,p,g,b) in it['route'] if jj==j}
            bl={b['part']:b for b in it['build'] if b['join']==j}
            rd=[(g,u,s,c,dm) for (jj,g,u,s,c,dm) in it['reading'] if jj==j]
            worst=''
            if rd:
                g,u,s,c,dm=max(rd,key=lambda r:(r[1]+r[4])-r[2])
                worst=f'g{g}: {u/GIB:.1f}+{dm/GIB:.2f} vs {s/GIB:.1f} (cap {c/GIB:.1f})'
            if bl:
                b0=max(bl.values(),key=lambda b:b['B'])
                need=max(b['B']+max(b['a1']-b['a0'],0) for b in bl.values())
                ratio=max((b['B']+max(b['a1']-b['a0'],0))/max(b['B'],1) for b in bl.values())
                diff=min(3*b['B']-(b['B']+max(b['a1']-b['a0'],0)) for b in bl.values())
                same=('max dev %.2f%%' % (100*max([abs(rt[p][1]-b['B'])/max(b['B'],1) for p,b in bl.items() if p in rt] or [0]))) if rt else 'n/a'
                gm=all(b['gpu']==b['placed'] and (p not in rt or rt[p][0]==b['gpu']) for p,b in bl.items())
                if diff<-(1<<20): tot["under>1MiB"]+=1
                print(f'| {q} | {j} | {b0["jt"]}/{b0["kind"]} | {e["state"]} {e["verdict"]} | {e["ev"]} | {len(bl)} | {b0["rows"]} | {b0["B"]/max(b0["rows"],1):.1f} | {max((b for _,b in rt.values()),default=0)/GIB:.3f} | {3*b0["B"]/GIB:.3f} | {need/GIB:.3f} | {ratio:.2f} | {diff/GIB:+.3f} | {same} | {gm} | {worst} |')
            else:
                print(f'| {q} | {j} | - | {e["state"]} {e["verdict"]} | {e["ev"]} | - | - | - | {max((b for _,b in rt.values()),default=0)/GIB:.3f} | {e["dem"]:.3f} | no BUILD_PROBE table built | - | - | - | - | {worst} |')
print(); print('totals:', dict(tot))
