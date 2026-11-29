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

## Checkpoint 4 (23:25)
- Review binary (wt-review-s6, b25915b4 + probe) shapes run, sequential (nointerrupt noconcurrent), unpinned + pinned, arms roff / rall:
  80/80 statements ok in each of 4 runs, 40/40 md5 equal to DuckDB CPU (developer's cpu oracle file runs/s6/shapes/cpu/results.jsonl); rall: 92 activated / 8 closed per run. Dirs $R/runs/s6r/shapes/{roff,rall,roff_pinned,rall_pinned}.
- Probe v1 (first non-terminal read per channel) was too blunt: 80 lines in every arm, all `completed=0 filters=0` (a preparation-time read precedes everything). Replaced by per-channel counters (nonterminal_reads / terminal_reads, summary at channel destruction). Rebuild + shapes `_v2` + TPC-H `p2_*` queued (background id bv80ipmlf).
- Timing t1: q5 q7 q8 q9 done; q18 q21 pending (lock contention ~15 min per query block).
- Agent B: reproduced `memory_refused` in engine with a stop-fraction TEST config (stop05, q3 join 15), result equal to off.
- Agent A: clang-tsan preset broken at base (re2/thrift include order under clang); working around with review-only CMAKE_CXX_FLAGS.

## Checkpoint 5: timing re-measurement DONE (t1; same binary wt-s6 b25915b4; allset vs off via SET; config md5 30cb0741; fresh process per query; 1 warm + 8 hot, first hot dropped; 2 processes per arm, ABBA/BAAB in one lock hold; 14 samples per arm; 24 processes rc 0)
| q | n off/allset | off | allset | delta | % | process medians off / allset | spread off / allset | result | gate |
|---|---|---|---|---|---|---|---|---|---|
| 5 | 14/14 | 684.9 | 629.8 | -55.2 | -8.1 | 685 685 / 627 631 | 34 / 26 | same | ok |
| 7 | 14/14 | 706.5 | 683.8 | -22.7 | -3.2 | 706 707 / 684 685 | 11 / 7 | same | ok |
| 8 | 14/14 | 896.4 | 847.7 | -48.7 | -5.4 | 897 896 / 847 849 | 10 / 80 | same | ok |
| 9 | 14/14 | 1407.2 | 1320.9 | -86.3 | -6.1 | 1405 1433 / 1310 1322 | 63 / 58 | same | ok |
| 18 | 14/14 | 1105.0 | 1017.0 | -87.9 | -8.0 | 1110 1105 / 1020 1014 | 39 / 33 | same | ok |
| 21 | 14/14 | 1111.8 | 1050.0 | -61.8 | -5.6 | 1108 1116 / 1048 1052 | 25 / 46 | same | ok |
| sum | | 5912 | 5549 | -363 | -6.13 | | | | none worse |
Developer (all vs base binary) on the same 6: -49.9 -21.2 -46.2 -111.7 -76.9 -69.1 = -375 ms. Reviewer: -363 ms. Consistent; q9 smaller here (-86 vs -112).

## Checkpoint 6 (23:44): ordering probe v2 on shapes DONE
- Probe (review/s6, sirius_dynamic_filter.cpp): per Channel, count `snapshot()` reads while not Terminal / Terminal; INFO summary at channel destruction.
- Shapes (40 statements x 2, sequential, unpinned), `SUFFIX=_v2 shapes.sh roff|rall nointerrupt noconcurrent`: both arms 80 channels with producers,
  nonterminal_reads total 182, terminal_reads total 652, filters 80; per-channel sequence identical position by position (0 diffs).
  => Early Probe Activation added no pre-Terminal Consumer read on any shape. (Baseline has 2 pre-Terminal reads per channel at preparation; 10 channels have 4+ in BOTH arms.)
- TPC-H p2_roff / p2_rall (q2 3 5 7 8 9 18 21) running.

## Checkpoint 7 (23:58): ordering probe v2 on TPC-H DONE (review binary, benchmark config, 3 iterations per process, roff then rall in one lock hold; dirs $R/runs/s6r/p2_{roff,rall})
| q | channels | filters | nonterminal reads off / all | terminal reads off / all | activations (all) |
|---|---|---|---|---|---|
| 2 | 15 | 13 | 58 / 58 | 31 / 31 | 12 |
| 3 | 6 | 6 | 168 / 168 | 312 / 312 | 6 |
| 5 | 12 | 12 | 180 / 180 | 315 / 315 | 15 |
| 7 | 12 | 15 | 201 / 201 | 342 / 342 | 15 |
| 8 | 12 | 12 | 201 / 201 | 351 / 351 | 21 |
| 9 | 6 | 9 | 210 / 210 | 258 / 244 | 15 |
| 18 | 6 | 6 | 117 / 117 | 210 / 210 | 9 |
| 21 | 9 | 9 | 210 / 210 | 378 / 378 | 15 |
Pre-Terminal reads are identical in both arms on every query: the reads before Terminal are the same ones the base makes (preparation / pinned-scan planning); early activation adds none.
Remaining: agent A (sanitizers; TSan + ASan clean so far, LSan positive control in progress), agent B (memory pressure table).
