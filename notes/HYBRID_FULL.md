# HYBRID_FULL: one-shot for whole-arriving builds vs PARTITION-only, with the transfer change and eager scans, in ONE binary

2026-11-28. Worktree `$R/wt-hybrid-full`, branch `proto/hybrid-full`. Scripts `$R/runs/hybridfull/bin/`, raw runs
`$R/runs/hybridfull/<tag>_<arm>_{a,b}/`, Quent `$R/telemetry/hybridfull_<label>/q<N>/`, tables `$R/runs/hybridfull/out/`.
(in progress; see checkpoint log at the end)

## Checkpoint log
- 04:47 build ok (interrupted run's uncommitted edits compiled unchanged; its "build failed" was only an interrupted ninja).
  Committed 905b9ade. Unit gate + q5 debug smoke of all arms queued.
- 06:05 unit gate done (expected by-design failures only), smoke ok, m1 chunk 1 done (q3 5 8), chunk 2 running
- 14:36 NVMe WIPED + restored (instance stop). Worktree, build, telemetry and the m1 block of the morning are gone as a
  usable set (only small files of m1 chunk 1 = q3 5 8 survive under runs/hybridfull/m1_*; a different build). Restart:
  new worktree + ONE fresh build of 905b9ade, new block `m2` = 8 arms (T S X HX HXF EX EHX EHXF) x 17 DF queries, 10 hot/arm
  (`bin/drive2.sh`), gates redone (`bin/unit.sh`, `bin/gate.sh nondf|logpass`). m1 is NOT pooled into the tables.
- 15:10 worktree created; first build attempt failed only because the recursive submodule checkout was still running.
- 22:12 resumed by a fresh agent: submodules now complete; rebuild of 905b9ade started (bin/build.sh, waits on the machine lock). abba.sh changed to ONE lock hold per query (forward then reversed arms). T binary $R/repo ae939824 is built (14:50).
- 22:21 build rc=0 at 22:21, HEAD 905b9ade clean. m2 chunk 1 started (drive2.sh).
- 22:43 m2 q3 done (1/17, all 16 rc=0, results identical). Per query ~7 min of lock + ~15 min lock wait (4+ other agents queue).
- 01:49 chunk 1 ended: 2/17 done, all rc=0. drive2.sh now checkpoints per query.
- 02:16 m2 q8 done (3/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:30 m2 q9 done (4/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:34 m2 q16 done (5/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:44 m2 q21 done (6/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 02:52 m2 q2 done (7/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:02 m2 q12 done (8/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:16 m2 q22 done (9/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:25 m2 q4 done (10/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:36 m2 q7 done (11/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:46 m2 q10 done (12/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 03:54 m2 q11 done (13/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:06 m2 q17 done (14/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:14 m2 q18 done (15/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
- 04:25 m2 q19 done (16/17 queries; non-zero rc so far: 0). Resume: rerun bin/drive2.sh
