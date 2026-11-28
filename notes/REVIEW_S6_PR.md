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

## Checkpoint 2 (static results so far, reviewer main thread)
- L2 dismissed: hint chain (`sirius_physical_operator::get_next_task_hint`, sirius_physical_operator.cpp:438) and walk both use ports of pipeline heads only; walk follows all ports -> over-approximation.
- L3 dismissed: STANDARD/MIXED hint (`peek_cross_schedule_kind`, join_cross_schedule.cpp:180) answers wait_build before wait_probe; a lower join never names its probe producer before its build pipeline finished (C1 => session Terminal).
- Session `complete()` (dynamic_filter_publisher.cpp:390-398) finishes every channel producer BEFORE storing terminal=true; channel flag set under mutex in finish()/freeze. No reordering hazard seen.
- `task_creator::schedule` (task_creator.cpp:443) does not coalesce/dedupe; a wake cannot be swallowed by an in-flight request.
- Filter targets come from `trace_probe_key(*left, ...)` (probe child only, descends build blocks) => every Producer of a scan's Channel is a probe-path ancestor; induction "scan starts only after each ancestor activated, activation => own session Terminal" holds for early and ordinary activation. channels_pending is a safety net (non-build-first / STANDARD upper joins).
- Agent B (static): admission's `try_to_read_only` fails while the downgrade executor holds a batch mutable for a spill copy -> spurious memory_refused under pressure (perf only).
- Probe: review/s6 adds `[review_s6] non-terminal channel read` INFO line in `sirius_dynamic_filter_set::snapshot()` (once per channel). Plan: TPC-H 22 + shapes, roff vs rall (scripts $R/runs/s6r/bin/{probe_tpch.sh,shapes.sh}), compare counts.
- Machine lock heavily contended by other agents (22:12-...): timing t1 + review build queued.

## Checkpoint 3: agent C (static design/docs/commits) reported. Key items to carry into findings
- C-P1 demand ignores batches claimed by a running CONCAT task (early_probe_activation.cpp:224-225; test :858-871 pins "claimed => admitted"). To verify: partially compensated by `used` (popped data still resident, task reservations).
- C-P2 header/doc "reads only lock-free state and repository sizes" false: repository mutexes + per-batch try-lock + allocations under op_state_mutex (cpp:197-209).
- C-P2 format churn in 31ce1984 (sirius_plan_comparison_join.cpp:734, 901-912): base 67aeb069 is not clang-format clean; belongs in #2570.
- C-P2 third accepted deviation (criterion 6 unvalidated under pressure) recorded nowhere in docs.
- C-P3 `_build_first` default true (hash_join.hpp:582) -> unknown join skips probe port (omitting direction); planner binds all joins today.
- C-P3 consumer/site operator kinds hard-coded (cpp:51-61, 282-291); early_probe_admission_spaces untested, silently drops unmatched GPU (sirius_engine.cpp:256-280); request_on_pipeline_close unsynchronized/no assert.
- Nits: "admission" banned bare by GLOSSARY but used in identifiers; GLOSSARY/header omit "or Consumer's pipeline finished"; closed counter doc; get_operators() copies.
- Deviations: D1-D8, D10 accept; D9 (no sanitizers) not acceptable. Commits coherent; split.status lacks lines for 96cae353, 9f411000, f8784aea. Size +2286; suggested split: Closure Wake (33675a0d) as own PR.
- No header cycle; setting gated like other test options; raw pointer lifetimes hold.
