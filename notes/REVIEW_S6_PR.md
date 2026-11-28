# Review - S6 eager probe scheduling (issue #1825) - IN PROGRESS (checkpoint file)

Snapshot: base 67aeb069; contract branch prod/s6-contract-2570 9f411000; head prod/s6 b25915b4.
Reviewer worktree: $R/wt-review-s6 (branch review/s6, from b25915b4). Sanitizer worktree: $R/wt-review-s6-tsan.
Reviewer run dir: $R/runs/s6r (bin/, logs/, t1_* timing).

## Checkpoint log
- start: read skill + references, design, impl notes, issue; read module source, join/pipeline/engine diff.
- timing session t1 started (q5 7 8 9 18 21; allset vs off, same binary wt-s6, 1 warm + 8 hot, ABBA/BAAB, one lock hold per query):
  `$R/runs/s6r/bin/session.sh t1 9 5 7 8 9 18 21`; raw $R/runs/s6r/t1_{allset,off}{1,2}/.
- delegated: (A) TSan/ASan + race tests, (B) memory admission + engine refusal, (C) design/docs/commit structure.
- mine: safety property (scan before filter), walk analysis, timing table, synthesis.

## Leads to verify (not findings yet)
- L1 `sirius_physical_hash_join::_build_first` defaults to true; a hash join never passed through `bind_partition_inputs`
  is treated by the walk as build-first (probe port skipped) -> possible under-approximation.
- L2 walk follows ports of pipeline heads only; a mid-pipeline operator with input ports would be missed.
- L3 a statically build-first lower join that negotiates STANDARD/MIXED at runtime: do scans behind its probe port start
  when the upper join activates early?
- L4 I1 (build CONCAT gets its request without the join's hint) on original_pipeline=false branch; CONCAT under memory backoff.
- L5 formatting churn in src/planner/sirius_plan_comparison_join.cpp (misaligned make_hash_join call).
- L6 admission bounds build demand only; nothing bounds early probe output (G7, q9 OOM reschedules 10 vs 2 at 20 GB).
