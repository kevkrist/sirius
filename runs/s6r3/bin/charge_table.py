#!/usr/bin/env python3
"""charge_table.py <label> [--it N]: per (query, join) of iteration N (default last) of runs/s6r3/<label>: the charged
Build-Progress Demand of each build partition against its measured need. Needs the [r3_dbg] lines of apply_r3dbg.py.
need(partition) = max(2 x bytes of the batch the join built on, those bytes + bytes its build task's stream kept for the
hash table). Reported per join: the partition with the smallest charge - need."""
import sys, re, glob, collections
R = '/opt/dlami/nvme/dfperf'; GIB = float(1 << 30)
label = sys.argv[1]; it_sel = int(sys.argv[sys.argv.index('--it') + 1]) if '--it' in sys.argv else -1
ep = re.compile(r"\[early_probe\] join (\d+) (activated|closed) verdict=(\w+) evaluations=(\d+).* gpu=(-?\d+) demand_gib=(-?[\d.]+) headroom_gib=(-?[\d.]+)")
rec = re.compile(r"\[r3_dbg\] record join (\d+) partition (\d+) bytes (\d+) rows (\d+)")
route = re.compile(r"\[r3_dbg\] route join (\d+) partition (\d+) placed_on (-?\d+) demand (\d+)")
build = re.compile(r"\[r3_dbg\] build join (\d+) partition (\d+) gpu (-?\d+) placed_on (-?\d+) build_decoded_bytes (\d+) build_rows (\d+) kind (\w+) join_type (\w+) stream_alloc_before (\d+) stream_alloc_after (\d+)")
dirs = sorted(glob.glob(f'{R}/runs/s6r3/{label}/tpch_*_q*'), key=lambda d: int(d.rsplit('_q', 1)[1]))
print('| q | join | type/table | verdict | parts | rows/part | recorded B/row | charge GiB | measured need GiB | charge / need | charge - need (bytes) | need / recorded bytes |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|')
tot = collections.Counter(); ratios = []
for d in dirs:
    q = d.rsplit('_q', 1)[1]
    for f in glob.glob(d + '/log_dir/sirius_*.log'):
        its = []; cur = None
        for line in open(f, errors='replace'):
            if '=== Pipeline Overview ===' in line:
                cur = dict(ep=[], rec={}, route={}, build={}, fail=0); its.append(cur); continue
            if cur is None: continue
            m = ep.search(line)
            if m: cur['ep'].append((int(m[1]), m[2], m[3], int(m[4]))); continue
            m = rec.search(line)
            if m: cur['rec'][(int(m[1]), int(m[2]))] = (int(m[3]), int(m[4])); continue
            m = route.search(line)
            if m: cur['route'][(int(m[1]), int(m[2]))] = (int(m[3]), int(m[4])); continue
            m = build.search(line)
            if m:
                g = m.groups(); cur['build'][(int(g[0]), int(g[1]))] = dict(gpu=int(g[2]), B=int(g[4]), rows=int(g[5]), kind=g[6], jt=g[7], table=max(int(g[9]) - int(g[8]), 0)); continue
            if 'falling back to DuckDB CPU' in line or 'Error executing query' in line: cur['fail'] += 1
        if not its: continue
        it = its[it_sel]; tot['iterations'] += 1; tot['failed'] += it['fail']
        for (j, state, verdict, ev) in it['ep']:
            tot[f'{state} {verdict}' + (' evaluations=0' if ev == 0 and state == 'closed' else '')] += 1
            parts = sorted(p for (jj, p) in it['build'] if jj == j)
            if not parts or not any((j, p) in it['route'] for p in parts):
                print(f'| {q} | {j} | - | {state} {verdict} ev={ev} | - | - | - | - | no reading or no BUILD_PROBE table | - | - | - |'); continue
            worst = None
            for p in parts:
                b = it['build'][(j, p)]
                if (j, p) not in it['route']: continue
                need = max(2 * b['B'], b['B'] + b['table']); charge = it['route'][(j, p)][1]
                rb, rr = it['rec'].get((j, p), (0, 0))
                row = (charge - need, charge, need, b, rb, rr)
                if worst is None or row[0] < worst[0]: worst = row
                tot['partitions'] += 1
                if charge < need: tot['partitions charge < need'] += 1
                if rb < b['B']: tot['partitions recorded bytes < built bytes'] += 1
                if rr != b['rows']: tot['partitions recorded rows != built rows'] += 1
            diff, charge, need, b, rb, rr = worst
            tot['joins with a reading and a built table'] += 1
            if diff < 0: tot['joins charge < need'] += 1
            if need > 0: ratios.append(charge / need)
            print(f"| {q} | {j} | {b['jt']}/{b['kind']} | {state} {verdict} | {len(parts)} | {b['rows']} | {rb / max(rr, 1):.1f} | {charge / GIB:.3f} | {need / GIB:.3f} | {charge / max(need, 1):.2f} | {diff:+d} | {need / max(rb, 1):.2f} |")
print(); print('totals:', dict(tot))
if ratios: print(f'charge / need over joins: min {min(ratios):.3f} max {max(ratios):.3f}')
