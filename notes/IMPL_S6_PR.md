# IMPL_S6_PR: production implementation of S6 (early probe scheduling, issue #1825)

Spec: `DESIGN_S6_PR.md` (all section-14 recommendations accepted by the user). Base: `prod/stack-2570-on-xfer` 67aeb069
(#2570 incl. shadow rule, rebased over the transfer PR). Worktree `$R/wt-s6` (measured binary), `$R/wt-s6-split` (per-commit
verification builds). Run dir `$R/runs/s6`. Status line and authoritative heads: section 0. Resume point: checkpoint log at the end.

## 0. Status and branch heads

**REVIEWED AND RESOLVED (2026-11-29): see section 6 (review resolution, new heads, gates on the final head) and section 7 (awaiting human decision). Current heads: `prod/s6` 61ba7deb, `prod/s6-contract-2570` c110a38d, on base 3de4ff90.** Sections 0-5 below describe the pre-review state (old base 67aeb069, heads b25915b4 / 9f411000) and are kept as the record of the first delivery; where section 6 contradicts them, section 6 holds.

Pre-review status: DONE (implementation + gates), not yet reviewed. 2026-11-28 22:05 UTC.

| Branch | Head | Content |
|---|---|---|
| `prod/s6-contract-2570` | **9f411000** | base 67aeb069 + C2 `96cae353` + C1 `9f411000` (to be moved into #2570) |
| `prod/s6` | **b25915b4** | contract branch + 7 commits: `33675a0d` Closure Wake, `7dc9844e` policy, `ed0fcef8` walk + latch, `31ce1984` join + wiring (default off), `adb67540` default filter_joins, `f8784aea` default all_joins, `b25915b4` docs + GLOSSARY |

Both are pushed to the fork by `backup.sh` as `dfperf/prod/s6-contract-2570`, `dfperf/prod/s6`. Worktrees: `$R/wt-s6`
(prod/s6, built), `$R/wt-s6-split` (detached series `split/s6` = same head, built, full unit suite ran here).
Verdict: G1 -546 ms (PASS, hint route), G2 -267, G4 +3, G3 55 joins activated / 0 held, G5 0 early scan tasks, G6 22/22,
G8 0 hangs / 40 shapes = CPU, shadow rule intact, pressure completes with equal results; G7 marginal (+2.8 / +3.9 GiB vs 3.5).

## 1. What was built

Naming: the repo's binding glossary (`src/op/dynamic_filter/GLOSSARY.md`) already defines **Early Probe Activation**, **Build
Layout Completion**, **Ordinary Probe Activation**, **Memory Admission**, **Consumer**, and lists "layout stable" as an Avoid
word. The code follows the glossary, not the design's working names: design "Early Probe Release" = code
`early_probe_activation`; "Layout Stable" = Build Layout Completion; "Started Scans" = **Started Consumers**; "release" in
this note = activation. Three terms were added to the glossary (Started Consumer, Build-Progress Demand, Closure Wake) and
the Early Probe Activation entry was changed to the started-consumers rule.

Contract commits for #2570 (branch `prod/s6-contract-2570`, on top of 67aeb069, to be moved into #2570):
- **C2** `feat(dynamic-filter): read channel and session terminal state without a lock`: `sirius_dynamic_filter_set::terminal()`
  (new) and `dynamic_filter_publication_session::terminal()` (now lock-free), each an `std::atomic<bool>` written once under
  the existing mutex at the transition; `snapshot().terminal()` reads the same flag. Test in `test_sirius_dynamic_filter.cpp`.
- **C1** `test(dynamic-filter): guarantee a finalized construction site leaves its session terminal`: paragraph in
  `docs/super-sirius/dynamic-filters.md` + release-build test (13 sections: single / multi batch publish, empty build,
  declined inventory, begin admitting no construction, declined task input, incomplete collection, owed publication that
  never ran, failed publication, cancelled, plan disabled by `restrict_replicas_to`, cross-rank merge without a filter, join
  without a Publication Plan) in `test_dynamic_filter_publisher.cpp`, tag `[dynamic_filter][publication_lifecycle]`.
  The `D_ASSERT` in `hash_join_partition_observer.cpp` stays.

S6 proper (branch `prod/s6`, on top of the contract branch):
- **Closure Wake** (`sirius_physical_operator::request_on_pipeline_close`, `sirius_pipeline::post_closure_wakes`): when a
  pipeline makes its transition to finished, the targets registered on its operators are collected under the status lock and
  one `task_creator::schedule(target)` per distinct, not yet finalized target is posted after the lock is released. It is the
  only notification S6 adds; no callback, no captured reference, nothing from a session / channel / first-pop lock.
- **Module** `src/op/early_probe_activation.{hpp,cpp}` (+ `early_probe_mode.hpp`): pure `decide_activation`,
  `admits_build_progress`, `charge_build_batch`; `started_consumers` walk; class `early_probe_activation` (latch: `bind`,
  `claim`, `close`, verdict, one INFO line, two counters); `wire_early_probe_activation` (post-planning pass: arms eligible
  joins, registers the Closure Wake on each join's own build PARTITION and on the construction site of every other join that
  publishes into the Channel of one of its Started Consumers).
- **Join** (`sirius_physical_hash_join`): `get_next_task_hint` BUILD_PROBE branch: `wait_for_build` -> if the probe side has
  not finished and `claim()` succeeds, name the probe producer for this one request; every other action calls `close()`;
  `on_finalize_operator` calls `close()`. `select_build_probe_action` is untouched. `bind_early_probe` decides eligibility
  (mode; build-first with a build CONCAT; not MARK; not right-family; inputs wired; probe side walkable).
  `bind_partition_inputs` records the build PARTITION / CONCAT / probe_drives on the join (`note_partition_inputs`).
- **Memory Admission** (design 6.2): per GPU of the query `used + demand <= stop`; `used = capacity - available`;
  `demand` = for every build batch still in the build CONCAT's input: landing bytes (if not resident on its GPU) + 2 x bytes;
  for every batch already deposited in the join's build port: landing + 1 x bytes; unpinned partitions charged to every GPU.
  Capacity and stop threshold come from the Sirius config of the space (`gpu_memory_space_config`), not from cuCascade.
- **Mode**: `operator_params::early_probe` (`off | filter_joins | all_joins`, default `all_joins`), no YAML key; internal
  setting `sirius_test_early_probe_activation` (exists only under `SIRIUS_ENABLE_TEST_OPTIONS=1`); copied to the join at
  planning. No `std::getenv` in operators.
- **Observability**: `[early_probe] join N activated|closed verdict=.. evaluations=.. filter_plan=.. started_consumers=..
  pending_channels=.. demand_gib=.. headroom_gib=..` (INFO, once per armed join); DEBUG `[early_probe] join N armed / not
  armed: <reason>`; counters `early_probe_activations`, `early_probe_activations_closed` in `dynamic_filter_stats`.
- **Docs**: `task-creator.md` (section "Early Probe Activation", scan scheduling strategy), `pipeline-execution.md` (Closure
  Wake; scheduler / filter independence wording), `dynamic-filters.md` (ordering), `memory-management.md` (Memory Admission of
  Early Probe Activation), `dynamic-filters-implementation-plan.md` (S6 as delivered), GLOSSARY.
- Not carried over from the prototype: throttle, option 2, gates 0 / 1, env switches, cuCascade patch, timer re-evaluation.

## 2. Deviations from DESIGN_S6_PR.md (each with its reason)

| # | Design | Built | Reason |
|---|---|---|---|
| D1 | Names `early_probe_release`, `release_verdict::layout_pending`, "Started Scans" | `early_probe_activation`, `activation_verdict::build_layout_pending`, "Started Consumers" | Binding repo glossary (see section 1) |
| D2 | Started-scans walk collects GPU_SCAN operators | Collects every Consumer of a started pipeline: scans AND `DYNAMIC_FILTER` operators (join-edge route); entries are (Channel, pipeline), deduplicated by Channel | A filter operator in a started pipeline would otherwise read a pending Channel. Over-approximation, allowed by design 5.3. Held joins on TPC-H: see G3 |
| D3 | `bind` + own-site wake in `bind_partition_inputs`, cross wakes in a later pass | Everything in one pass, `wire_early_probe_activation`, called by `sirius_engine` between `create_query` and `start_query` | Operators learn their pipeline only in `planner::query` construction; one pass means mode `off` registers nothing at all |
| D4 | `used = max_memory - available`, stop from Sirius config | `used = configured capacity - available`; capacity and stop from Sirius config | `memory_space::get_max_memory()` is the reservation limit, not the capacity; cuCascade's own thresholds are measured from the capacity |
| D5 | demand over the build CONCAT's input repository | plus the batches already deposited in the join's build port (1 copy: the hash table) | Multi-partition builds are evaluated again while some partitions are already deposited |
| D6 | Closure Wake posted after `notify_downstream_pipelines` | posted before it (still after the status lock is released) | The downstream notification recurses into parent pipelines and can finish the query; posting first keeps the wake on the same lifetime footing as the consumer scheduling |
| D7 | log line `{released|closed}` | `activated|closed` + `evaluations=<n>` | Glossary; `evaluations=0` separates "never waited for a build in BUILD_PROBE mode" from "held" |
| D8 | one commit per plan step 3..11 | steps 6, 7, 8 are one commit | arming, wake wiring and Memory Admission are one pass / one latch; splitting them needs stub code |
| D9 | T11 under ASan, T12 TSan loop, sanitizer builds | not run | no sanitizer build on this box within the session; covered by reasoning (no stored callback; latch under `op_state_mutex`) and by the interrupt runs of G8 |
| D10 | T7 (I1) as a fixture test on both `original_pipeline` branches | pinned in three parts: the hint names the build producer again on every request after the one redirect (unit), a closing pipeline posts its wakes on both branches (unit), every TPC-H / shape run completes all builds | a fixture that runs real CONCAT tasks through both branches is an engine test; the engine runs cover it |

## 3. Tests

Unit tests (all in `sirius_unittest`; run under the lock with `$R/runs/s6/bin/ut.sh '<spec>'`):

| Design test | Where | What it pins |
|---|---|---|
| T1 | `test_early_probe_activation.cpp` "decide_activation opens only when every condition holds" | all 32 combinations; precedence eligibility > layout > session > channels > memory |
| T2 | same file, "admits_build_progress ..." and "charge_build_batch ..." | equality admits; one tight GPU refuses; no demand; already above stop; saturation; demand without a GPU; unpinned / foreign placement charged to every GPU |
| T3 | "started_consumers lists the Consumers a probe side starts" | linear chain (deduplicated Channel), build-first lower join (build side only, rest of its pipeline excluded), probe-driven lower join (both sides + its pipeline), multi-input operator (all ports), stacked joins, depth guard -> no answer |
| T4 | "early_probe_activation activates at most once and stays closed" | unbound = ineligible; one activation; close before the conditions wins; counters |
| T5 | "a hash join names its probe producer once Build Layout Completion and its session allow" | both orders (layout then session, session then layout); exactly one redirect; later hints name the build producer (I1, part 1); own-site Closure Wake registered |
| T6 | "a pending Producer on a Started Consumer's Channel holds the join until it is Terminal", "a Producer in the join's own probe subtree does not hold it" | cross-producer wake registered on the other join's construction site; held with `channels_pending`; opened by the other session Terminal, by the scan pipeline finishing, or superseded by a deposit; stacked probes are not held |
| T7 | T5 + `test_pipeline_closure_wake.cpp` (both `original_pipeline` values) + engine runs | see deviation D10 |
| T8 | "a join whose session ended without a filter is still activated early", "the mode decides which joins are armed" | declined / cancelled / empty attempt -> activated without a filter; `filter_joins` leaves a plan-less join alone; `off` arms nothing and registers no wake |
| T9 | "an armed join that never waits for a build is closed, not activated" | empty build (STANDARD path, closed at finalize); probe side already finished -> not named |
| T10 | "Memory Admission refuses a join whose build would not leave room, and is read again" | refused then admitted on a later pass (pending batch claimed); exact fit admits; refused -> Ordinary Probe Activation; writer-held batch -> refused for that pass; no GPU -> refused |
| T11 | `test_pipeline_closure_wake.cpp` "a Closure Wake for a retiring query is dropped" | queued wake holds one work lease and is discarded; quiescing query queues nothing. ASan not run (D9) |
| T12 | not written as a loop test (D9) | the latch is only touched under `op_state_mutex`; the wake is posted after `pipeline_finished` is visible |
| T13 | "join shapes outside Early Probe Activation are never armed" | MARK, RIGHT, RIGHT_SEMI, RIGHT_ANTI. STANDARD / MIXED: engine evidence (`evaluations=0` joins, e.g. q2 j42 MIXED_JOIN) |
| T14 | contract branch: `[dynamic_filter][channel_lifecycle]`, `[dynamic_filter][publication_lifecycle]` | C2, C1 |
| T15 | engine, separate TEST configs (section 4, "pressure") | not a unit test: a small-GPU config under `test/cpp/config` was not added |

Closure Wake unit tests (`[pipeline][closure_wake]`): each target requested once, after the operator is finalized and the
pipeline reports finished, with the status lock free (probed from another thread); a finalized target is skipped; a
failing post does not escape the closure; retiring query drops the request.

Results: `[early_probe],[closure_wake]` 18 cases green on the measured build. Per-commit verification (`$R/runs/s6/split.status`):
build + focused tags green at 33675a0d, 7dc9844e, ed0fcef8, 31ce1984, adb67540. **Full suite on the final tree b25915b4**
(`pixi run make test` in `$R/wt-s6-split`, log `$R/logs/s6_make_test.log`): 8 shards, context, cuda_fault, fault_mgpu,
multi_gpu (161 cases), late_mat, late_mat_fused all exit 0. `pre-commit run -a`: every hook passes on the changed files;
clang-format reformats one file this work does not touch (`test/cpp/config/test_config_create.cpp`, already unformatted
in the base). Sanitizer builds: not run.

Exact commands: `flock $R/machine.lock pixi run make test` (in the worktree); focused:
`pixi run build/release/test/cpp/sirius_unittest "[early_probe],[closure_wake]"`,
`"[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle]"`.

## 4. Gates (section 11 of the design), one session vs the base build

Session: tag `g1`, 2026-11-28 18:04 - 20:24 UTC, 22 queries x 4 arms x 2 fresh processes x (1 warm + 5 hot), first hot dropped
(8 hot samples per arm and query), per query ONE lock hold with the order base, all, filter, off, off, filter, all, base;
176 processes, all rc 0. Arms: **base** = `$R/wt-stack` (prod/stack-2570-on-xfer 67aeb069); **all** = `$R/wt-s6` default
(`all_joins`); **filter** / **off** = same binary with `SET sirius_test_early_probe_activation` (test options). Config:
`/home/ubuntu/sirius/specific_config.yaml` unmodified (md5 30cb0741...). Measured binary: tree ce0c7771 = final tree b25915b4
minus two cosmetic changes made afterwards (a header file comment reflowed, one unused test constant removed); the final
tree was rebuilt and passed the whole unit suite, its timing was not re-measured.
Scripts `$R/runs/s6/bin/` (`session.sh`, `one_query.sh`, `table.py`, `g3.py`, `pressure.py`, `shapes*.py|sh`), raw
`$R/runs/s6/g1_<arm><n>/`, tables `$R/runs/s6/out/`.

### 4.1 Summary

| Gate | Requirement | Result | Verdict |
|---|---|---|---|
| G1 suite, all_joins vs base | <= -450 ms; no query worse than max(3%, 10 ms) | **14881 -> 14335 ms = -546 ms (-3.67%)**; worst query +0.7 ms (q19) | **PASS** (hint route; contingency variant B not needed, not built) |
| G2 suite, filter_joins vs base | <= -260 ms | **-267 ms (-1.79%)**; worst +9.7 ms (q9, 0.7%) | PASS (by 7 ms) |
| G4 off vs base | within +-30 ms | **+3 ms (+0.02%)**; largest |delta| 10.2 ms (q9, 0.7%) | PASS |
| G3 release log | every eligible join activated, none held | 55 distinct joins activated in each of 12 hot windows per process pair (660 activations), **0 held** (0 `channels_pending`, 0 `memory_refused`, 0 `session_pending` at close); 3 joins per pass closed with `evaluations=0` (never BUILD_PROBE: q2 j42 MIXED_JOIN, one each in q17, q20); filter_joins arm: 42 activated, 0 held; off arm: no line | PASS. (Design said 56 on the old tip; the base here is about 80 main commits newer + shadow rule + transfer PR, the count is what this base arms in BUILD_PROBE mode) |
| G5 ordering | 0 consumer scan tasks before a publication targeting the scan; DYNAMIC_FILTER rows equal | Quent (`out/g5_quent_*.md`): 176 join-instances per process, **0 consumer scan tasks started before publication** (all1, all2, base1); smallest gap publication -> first consumer task created +0.037 ms (base +0.236), median 0.10 ms (base 2.43). TRACE pass (`out/g5_cmp_logs.md`, 22 queries): `[dynamic_filter_key]` sets equal 22/22, compressed-scan "kept" classes equal 22/22, rows in / out of all 44 DYNAMIC_FILTER operators equal 22/22, rows produced by every operator equal 20/22; q11 and q16 differ only in SORT_SAMPLE / SORT_PARTITION, whose sampled rows also differ between two iterations of the base itself | PASS |
| G6 results | 22/22 identical | 22/22 identical in all four arms, every process (q11 after sorting) | PASS |
| G7 memory (q18) | resident batches <= base + 3.5 GiB on the worst GPU; 0 OOM / retry / downgrade lines | q18 worst GPU resident batches: base 15.7 / 15.7 GiB (2 processes, median of hot), all 18.5 / 19.6 = **+2.8 / +3.9 GiB**; batch + reservations 52.3 / 51.6 -> 53.8 / 55.1 of 85.5 GiB. No other query grows (q9 14.1 -> 10.7). 0 OOM / retry / downgrade lines in the 44 `all` processes | **MARGINAL**: +3.9 in one of two processes exceeds the 3.5 bound by 0.4 GiB (batch granularity on this query is about 0.8 - 1 GiB; q1, which has no join, moves 15.6 -> 16.4 between base processes) |
| G8 shapes | 0 hangs, equal to DuckDB CPU | 40 statements (the verifier's 37 + 3 added: two zero-row builds, a stacked chain without filters) x 2, then 15 interrupts each followed by a normal query, then 2 connections x 8 statements concurrently. Unpinned: base, all, filter, off: **0 hangs, rc 0, 40/40 equal to DuckDB CPU**, concurrent 16/16 equal, after-interrupt 16/16 correct, 13 of 15 interrupts landed mid-query. Pinned / compressed (7 tables pinned with compression plans): base, all: 40/40 equal to CPU, 0 hangs, concurrent 16/16, 5 of 15 interrupts landed (queries take 50 ms). `all` activations: 173 unpinned / 175 pinned, 0 held. One shape (2 statements) falls back to DuckDB in every arm ("arbitrary join conditions") | PASS |
| Shadow rule (Q12) | q21 j18, q8 j41 still shadowed | `[dynamic_filter_key] ... join=18 ... reason=shadowed` (q21) and `join=41 ... reason=shadowed` (q8) in both iterations of the TRACE pass, base and all; all other key lines equal | PASS |
| Pressure (Q6, TEST configs only) | early probe output under pressure: refusal or completion with downgrade, no OOM failure, results equal | see 4.4: 15 (query, config) pairs at 20 / 16 / 12 / 11 / 10 GB per GPU: all rc 0, all results equal to base, hundreds of downgrade lines, OOM reschedules in both arms. **No `memory_refused` occurred in an engine run** (CORRECTED in section 6.2, item 8: it does occur, e.g. TEST config with a low stop fraction on q3 join 15, and q9 join 32 at 20 GB on the final head) | PASS for "completes under pressure"; the refusal path is now also covered by an engine-level test |

### 4.2 Timing table (medians of 8 hot samples, ms)

| q | base ms | all_joins ms | delta | % | filter_joins delta | off delta | results (4 arms) |
|---|---|---|---|---|---|---|---|
| 1 | 467.6 | 466.1 | -1.4 | -0.3 | +3.2 | -1.5 | same |
| 2 | 154.0 | 128.8 | -25.2 | -16.4 | -25.2 | +0.1 | same |
| 3 | 619.8 | 575.2 | -44.6 | -7.2 | -41.0 | -1.5 | same |
| 4 | 307.5 | 307.7 | +0.3 | +0.1 | +0.4 | +1.0 | same |
| 5 | 677.5 | 627.6 | -49.9 | -7.4 | -43.7 | +1.8 | same |
| 6 | 378.1 | 377.9 | -0.2 | -0.0 | -0.5 | -0.8 | same |
| 7 | 705.9 | 684.7 | -21.2 | -3.0 | -19.3 | +0.0 | same |
| 8 | 897.6 | 851.4 | -46.2 | -5.2 | -48.2 | +0.2 | same |
| 9 | 1414.0 | 1302.3 | -111.7 | -7.9 | +9.7 | +10.2 | same |
| 10 | 883.6 | 874.0 | -9.6 | -1.1 | -6.8 | -8.8 | same |
| 11 | 175.2 | 174.2 | -1.0 | -0.6 | +1.0 | +2.5 | same |
| 12 | 688.6 | 682.2 | -6.4 | -0.9 | -6.8 | -0.2 | same |
| 13 | 1270.8 | 1264.6 | -6.2 | -0.5 | -2.4 | -4.1 | same |
| 14 | 691.0 | 647.5 | -43.5 | -6.3 | +0.5 | -4.8 | same |
| 15 | 530.3 | 530.5 | +0.1 | +0.0 | +0.5 | +1.2 | same |
| 16 | 301.0 | 284.5 | -16.5 | -5.5 | -18.7 | +5.9 | same |
| 17 | 497.6 | 496.7 | -0.9 | -0.2 | -0.5 | -0.2 | same |
| 18 | 1100.0 | 1023.1 | -76.9 | -7.0 | -2.5 | +0.5 | same |
| 19 | 867.3 | 868.0 | +0.7 | +0.1 | +0.9 | +0.8 | same |
| 20 | 753.7 | 751.5 | -2.2 | -0.3 | -0.4 | +1.3 | same |
| 21 | 1118.5 | 1049.4 | -69.1 | -6.2 | -64.0 | -0.9 | same |
| 22 | 382.0 | 367.1 | -14.9 | -3.9 | -3.0 | -0.0 | same |
| sum | 14881 | 14335 | -546 | -3.67 | -267 | +3 |  |

Per-query all_joins gains match the prototype's (PROTO_EAGER 6.2: q2 -24, q3 -42..-47, q5 -49, q7 -22, q8 -36..-41, q9 -80..-86,
q14 -53, q16 -22, q18 -83, q21 -57, q22 -15); q9 is larger here (-112). filter_joins: the joins without a Publication Plan
(q9, q14, q18, q22, part of q5 / q8 / q10 / q21) account for the 279 ms difference to all_joins.

### 4.3 Activation log, all_joins arm (first process; every hot window identical)

| q | joins activated | of which without a Publication Plan | closed, never waited (evaluations=0) | held | max demand GiB | min headroom GiB |
|---|---|---|---|---|---|---|
| 1 | 0 | 0 | 0 | 0 | 0.00 | 0.00 |
| 2 | 4 | 0 | 1 | 0 | 0.87 | 50.36 |
| 3 | 2 | 0 | 0 | 0 | 5.71 | 50.42 |
| 4 | 0 | 0 | 0 | 0 | 0.00 | 0.00 |
| 5 | 5 | 1 | 0 | 0 | 2.89 | 50.60 |
| 6 | 0 | 0 | 0 | 0 | 0.00 | 0.00 |
| 7 | 5 | 0 | 0 | 0 | 2.90 | 49.81 |
| 8 | 7 | 2 | 0 | 0 | 5.30 | 47.44 |
| 9 | 5 | 3 | 0 | 0 | 9.72 | 40.65 |
| 10 | 3 | 1 | 0 | 0 | 0.46 | 50.89 |
| 11 | 4 | 0 | 0 | 0 | 0.01 | 51.27 |
| 12 | 1 | 0 | 0 | 0 | 1.44 | 51.09 |
| 13 | 0 | 0 | 0 | 0 | 0.00 | 0.00 |
| 14 | 1 | 1 | 0 | 0 | 4.38 | 47.09 |
| 15 | 2 | 2 | 0 | 0 | 0.00 | 51.24 |
| 16 | 1 | 0 | 0 | 0 | 3.46 | 50.72 |
| 17 | 1 | 0 | 1 | 0 | 0.00 | 51.28 |
| 18 | 3 | 1 | 0 | 0 | 3.14 | 47.09 |
| 19 | 1 | 0 | 0 | 0 | 0.04 | 51.27 |
| 20 | 3 | 0 | 1 | 0 | 0.02 | 51.24 |
| 21 | 5 | 1 | 0 | 0 | 3.81 | 49.10 |
| 22 | 2 | 1 | 0 | 0 | 0.53 | 50.65 |

Headroom = stop threshold (0.6 x 85.5 GiB = 51.3 GiB) - usage; the tightest activation is q9 (demand 9.7 GiB, headroom 40.7 GiB).

### 4.4 Pressure runs (separate TEST configs `$R/runs/s6/pressure/test_config_<N>g.yaml`; NOT benchmark numbers)

Each config = `specific_config.yaml` with `usage_limit_bytes: <N>GB` instead of `usage_limit_fraction: 0.9` and the Quent
output directory moved to NVMe. 3 iterations, base then all, one lock hold. Table `out/pressure.md`.

| config | queries | results all = base | `[early_probe]` lines of evaluated joins: total / activated / refused (3 iterations each) | lines of joins that left BUILD_PROBE (evaluations=0) | pressure evidence |
|---|---|---|---|---|---|
| 20 GB | 3 5 9 18 21 7 | 6/6 | 75 / 75 / 0 | 0 | monitor downgrade lines 44 - 768 per process; OOM reschedule lines q9 base 2, all 10; q18 base 2, all 0 |
| 16 GB | 9 18 8 | 3/3 | 42 / 42 / 0 | 3 (q9 j32) | downgrade lines 112 - 841; reschedules q18 base 0, all 6 |
| 12 GB | 3 | 1/1 | 6 / 6 / 0 | 0 | q3 j15 admitted with demand 5.709 vs headroom 5.842 GiB; downgrade lines 440 / 266 |
| 11 GB | 3 | 1/1 | 3 / 3 / 0 | 3 (q3 j15) | downgrade lines 478 / 408 |
| 10 GB | 3 5 12 14 | 4/4 | 24 / 24 / 0 | 3 (q3 j15) | downgrade lines 370 - 1292; q14 603 reschedule lines in both arms |

Reading: with early probe output buffered while the build moves, every query completes with the ordinary downgrade /
OOM-retry machinery and returns the base's result. Where the build no longer fits, the join leaves BUILD_PROBE at sizing and is
never a candidate, so the Memory Admission never had to refuse; its closest call is q3 at 12 GB (0.13 GiB to spare).
(CORRECTED, section 6.2 item 8: this held only for these configs and the old demand accounting.)

## 5. Open items

1. **Review cycle not done here.** Plan step 12 (reviewer agent: liveness, lock / notification ordering, teardown, memory
   progress) is the orchestrator's next step; nothing in this branch has been reviewed by another agent.
2. **G7 is marginal** (q18 +3.9 GiB in one of two processes against a 3.5 GiB bound). The growth is the buffered probe output
   of q18's join without a Publication Plan, which the design expects; no pressure exists at 19.6 of 85.5 GiB.
3. (CORRECTED, section 6.2 item 8: the refusal is reachable in an engine run and is now tested at engine level.) **`memory_refused` never happened in an engine run** (benchmark config: tightest headroom 40.7 GiB; TEST configs: the
   join leaves BUILD_PROBE first). Covered by unit tests (T2, T10) only. Under the 20 GB TEST config q9 took more OOM
   reschedules with early activation (10 lines vs 2) and still finished faster with the same result: the rule keeps the
   build's bytes free, it does not make early probe output free of cost under pressure.
4. **Cross-producer Closure Wake and `channels_pending` never fired** on TPC-H or the shapes (0 held joins). Unit-tested
   only (T6). The over-approximation D2 (DYNAMIC_FILTER operators as Started Consumers) held no join either.
5. **Sanitizers not run** (ASan for T11, TSan loop T12). T12 has no dedicated test.
6. **T15 as a repository test** (small-GPU config under `test/cpp/config`) was not added; pressure was validated with the
   separate TEST configs above.
7. **Final tree timing not re-measured**: the measured binary predates two cosmetic edits (comment reflow in
   `early_probe_activation.hpp`, unused constant in the test). `$R/wt-s6` was rebuilt at the final tree afterwards.
8. In the shapes runs the two concurrent connections of the `filter` / `off` arms ran with the default mode: the internal
   setting is per session and `cursor()` opens a new one (32 activations in the `off` arm come from there).
9. The S6 issue text (#1825) still states the literal Relevant-Producers rule and the subscription wording; the user
   accepted the three deviations, the issue was not edited. `dynamic-filters-implementation-plan.md` records them.
10. Combined arm S + X + all_joins is what was measured here (the base already contains the transfer PR): -546 ms on top of it.
11. pre-commit: clang-format wants to reformat `test/cpp/config/test_config_create.cpp`, which this work does not touch.

## 6. Review resolution (2026-11-29; answers REVIEW_S6_PR.md)

New base `prod/stack2-2570-on-xfer` 3de4ff90 (the old base 67aeb069 was rewritten). The 9 old commits rebased without a conflict. Old heads kept: `prod/s6-pre-review` b25915b4, `prod/s6-contract-2570-pre-review` 9f411000. New heads: section 6.1. All fixes are folded into the commits that own the text (`$R/runs/s6v/bin/fold.py`, per file 3-way: a change lands in the first commit that has the text it changes); no fixup commit is left.

### 6.1 New heads

| Branch | Head | Content |
|---|---|---|
| `prod/s6-contract-2570` | **c110a38d** | base 3de4ff90 + C2 + C1 (to be moved into #2570) |
| `prod/s6` | **61ba7deb** | contract branch + 7 commits |
| `prod/s6-pre-review`, `prod/s6-contract-2570-pre-review` | b25915b4, 9f411000 | the reviewed heads on the old base 67aeb069 |

Series (author and committer = identity of `pr2570`, no trailer):
- `97350d6c feat(dynamic-filter): read channel and session terminal state without a lock`
- `c110a38d test(dynamic-filter): guarantee a finalized construction site leaves its session terminal`
- `ccf72229 feat(pipeline): request operators when a pipeline finishes`
- `c4a3b398 feat(hash-join): decide Early Probe Activation and its Memory Admission`
- `7c0fa8a3 feat(hash-join): find a probe side's Started Consumers and latch one early activation`
- `eea0c79c feat(hash-join): activate the probe side early, off by default`
- `95e385b5 feat(hash-join): activate the probe side early for joins that publish dynamic filters`
- `ac375646 feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join`
- `61ba7deb docs(hash-join): document Early Probe Activation`

Worktrees: `$R/wt-s6` (prod/s6, full build, timed binary), `$R/wt-s6-split` (per-commit walk + full suite), `$R/wt-review-s6-tsan` (branch `san/s6` = head + 2 san-only commits). Scripts and raw output: `$R/runs/s6v/`.

### 6.2 Per finding

**F1 (P2) Build-Progress Demand dropped to zero while a CONCAT task held the batch. FIXED by counting held batches, plus "a refusal is final".**
- Why not "a refusal is final" alone: the undercount is not limited to a second evaluation. Memory Admission is first read when every other condition holds, and that moment can be mid-CONCAT without any earlier refusal: (a) a join held by `channels_pending` or `session_pending` is first measured when the other Producer's Construction Site finishes; (b) the Closure Wake of Build Layout Completion is only queued before the downstream notification that starts the build CONCAT, so the CONCAT's claim can run before the join's hint. A final refusal does not make that first reading right. The property "a batch's demand never decreases before its hash table is built" needs the held batches in the sum.
- What changed: `sirius_physical_concat` records, under its existing mutex, the decoded bytes its tasks have claimed per partition (`claimed_input_bytes()`, monotone; `plan_pull_for_partition` now returns the group with its byte sum, which it computed already). `early_probe_activation::memory_admitted` charges every batch still in the build CONCAT's input (landing + 2 copies, as before) and then every claimed byte as landing + 2 copies (residency of a claimed batch can no longer be read, so it is charged as not resident). The repository is read first, the claimed bytes second: a batch claimed in between is counted twice, never missed. The join's build port is no longer read and `deposited_build_copies` is gone: no hash table is built while the latch is armed (the latch closes at the first `schedule_build`), so every claimed byte is still owed its copies; the copy that has turned into usage by then is over-counted, i.e. the rule errs towards refusing. One constant `build_copies = 2`, `charge_build_batch` lost its `copies` parameter.
- "A refusal is final" was adopted as well, for a different reason (reviewer F5 d): with a stable demand a later reading can only differ through `used`, and re-reading on every hint pass repeats repository scans and per-batch try-locks under `op_state_mutex` for a join that is short of memory. Now there is exactly one Memory Admission reading per join; `claim` closes the latch on `memory_refused` (log line `closed verdict=memory_refused` with the demand and headroom of that reading).
- Cost of the choice: `claimed_input_bytes()` is one mutex + one small vector copy per join per query; the CONCAT's claim adds one saturating add under a lock it already holds. Lock order `op_state_mutex` -> CONCAT `lock` (the CONCAT never calls into the join under its mutex).
- Exception to "final" (reviewer F5 c, subagent finding E; small and clearly correct, so fixed): a reading that meets a build batch a writer holds (`try_to_read_only` fails, e.g. the downgrade executor during a spill copy) decides nothing. The latch stays armed with verdict `memory_refused` and the reading is repeated at the next request; only a complete reading can close the latch. Without this, "final" would have turned one overlapping spill copy into a lost activation.
- Tests: the developer test that pinned the wrong behaviour ("once its CONCAT claimed it the join is admitted") is replaced in `test_early_probe_activation.cpp` "Memory Admission refuses a join whose build would not leave room, for good": pending batch needs two copies; exact fit admits; **a batch its CONCAT task holds is still owed its copies** (refused with room for 2 copies, admitted with room for landing + 2); **a refusal is final** (the repository emptied afterwards does not activate; Ordinary Probe Activation follows at the deposit); writer-held batch leaves the join armed and it is activated once the writer is gone; no GPU refused. `test_physical_concat.cpp` "sirius_physical_concat records the bytes its tasks have claimed per partition". `charge_build_batch` unit sections updated.

**F3 (P2) header / docs said `claim` reads only lock-free state and repository sizes. FIXED by telling the truth; locking not removed.**
- `early_probe_activation.hpp` @file and `task-creator.md` now state: no lock while a condition other than Memory Admission is pending; the one Memory Admission reading takes, one at a time and always after `op_state_mutex`, the input repository's mutex, a shared try-lock per waiting batch, and the build CONCAT's mutex; cost linear in the number of waiting build batches.
- Why the locking stays: sizes and residency of a batch are only readable through a batch accessor (`get_batch_rows_and_bytes` itself takes `to_read_only()`), and the repository offers no lock-free listing. Removing them would need a per-partition byte and residency ledger maintained by PARTITION and the downgrade executor: a larger change with its own races. With one reading per join the cost is bounded.

**F4 (P2) clang-format churn in `sirius_plan_comparison_join.cpp`. REMOVED.** S6's diff in that file is the one line `join->early_probe = params.early_probe;`. Item for #2570: the base is not clang-format clean at `sirius_plan_comparison_join.cpp:734` (`discovery_runs` alignment) and `:901-912` (`make_hash_join` call); pre-commit reformats them whenever the file is touched (commit with the two hunks unstaged, or fix in #2570).

**F6 (P3) `_build_first` defaulted to true.** The join now stores `input_order {unbound, build_first, probe_first}` (private), set by `note_partition_inputs`; `build_first()` is false for an unbound join, so `started_consumers` follows all its ports (the over-approximating direction) and `bind_early_probe` does not arm it. Test: T3 section "a lower join that was never told which side starts first contributes both sides" (`partitioned_join_options::bind_inputs`). The operator kinds in `consumed_channel` / `wire_early_probe_activation` stay hard-coded (not requested; a new Consumer kind has to be added there, as in the scan-binding code).

**F7 (P3) admission-spaces helper.** Moved out of `sirius_engine.cpp` into the module as `op::memory_admission_spaces(gpu_spaces, configs, active_gpu_ids)` and tested ("memory_admission_spaces lists every GPU of the query or none"). An active GPU without a memory space or without a configuration is no longer dropped: a WARN line names it and the result is empty, so every armed join is refused Memory Admission and keeps Ordinary Probe Activation (dropping only that GPU would admit builds against GPUs that were never measured). `request_on_pipeline_close` "before start" debug check: NOT added (an operator has no cheap, race-free view of "the query has started"; the header keeps the contract sentence).

**F8 (P3) docs.** `dynamic-filters-implementation-plan.md` records the third accepted deviation (criterion 6: validated by unit tests and one forced refusal with a test-only memory configuration; bounds the build only). GLOSSARY and the header carry "or that Consumer's pipeline has finished". Bare "admission" removed from identifiers: `early_probe_activation::memory_admission_space`, `memory_admission_spaces`. GLOSSARY "Build-Progress Demand" says it counts a batch a running CONCAT task holds. `memory-management.md`: new demand formula, one reading, final refusal, and the explicit statement that the rule bounds the build only and reserves nothing.

**F2 (P2) sanitizers / race tests. ADOPTED + RUN.**
- The reviewer's 10 cases (`review/s6-tsan` 2f9fce0b) were rewritten into the files and commits they belong to (no "review" wording, tags inside the existing selections, iteration counts and assertions kept): 3 terminal-state race cases in the contract commit C2 (`test_sirius_dynamic_filter.cpp` x2, `test_dynamic_filter_publisher.cpp` x1, tags `[dynamic_filter][channel_lifecycle|publication_lifecycle][concurrent]`); 2 Closure Wake cases in c3 (`test_pipeline_closure_wake.cpp`: wake racing query retirement; non-standard exception from `schedule`); 5 join-level cases in c6 as `test/cpp/operator/test_early_probe_activation_races.cpp` (`[early_probe][race]`: closure vs ordinary request, finalize vs closure, many concurrent requests, finalize between a wake's check and its answer, undelivered wake leaves the join armed). Shared helpers: `test/cpp/utils/thread_race_test_utils.hpp` (C2), fixture `test/cpp/operator/early_probe_test_utils.hpp` (c6; `test_early_probe_activation.cpp` uses it).
- Found while adopting: `sirius_pipeline::post_closure_wakes` caught only `std::exception`; anything else escaped `update_pipeline_status` before the downstream notification and the completion. Now `catch (...)` as well, reported to the query the same way; the two tests assert `CHECK_NOTHROW` (c3, c6).
- Clang sanitizer build fix 5634c746: NOT adopted. It is an environment-variable hook (`SIRIUS_REVIEW_INC` pointing at copies of `duckdb/third_party`) in `cmake/sirius-duckdb-provider.cmake`, not a fix. Follow-up outside S6: the `clang-tsan` / `clang-asan` presets do not build at the base because conda clang keeps `-isystem $CONDA_PREFIX/include` ahead of DuckDB's third-party include directories (re2, thrift, fmt); a real fix orders those directories in `sirius_duckdb_dependency`. Same for the LeakSanitizer hole: `test/cpp/unittest.cpp:214` ends with `std::quick_exit`, which skips the leak check (09af3e90 adds an explicit `__lsan_do_leak_check()` behind an env var; not adopted).
- Sanitizer runs on the final head: branch `san/s6` = final head + those two san-only commits, worktree `$R/wt-review-s6-tsan`, scripts `$R/runs/s6v/bin/{sbuild,srun}.sh`. Results: section 6.3. ASan and LeakSanitizer: 0 reports. TSan: 0 reports on the 82 unit-level cases (run on the head before the engine-level test was added, `tsan_s6.log`); with the two engine-level cases (a real engine in the test process) 14 reports whose racing accesses are all inside DuckDB's bundled jemalloc (`base.c:545`, `tcache.c:382/401`, the family the reviewer saw) and one inside cuCascade's `cuda_event_completion_poll.hpp:71` (`bump_ticket`); none of the racing accesses is in code this work adds or changes. Pre-existing, not S6; listed as a follow-up with the clang preset.

**F9 (P3) per-commit build evidence.** Every commit of both branches was built (`sirius_library sirius_unittest sirius_cuda_fault_test`, release) and ran its own tests: section 6.3.

**Item 8, "memory refusal is unreachable in an engine run": CORRECTED, and now an engine test.** Sections 4.1 (Pressure row), 4.4 and 5.3 above are wrong on this point: the reviewer reproduced `[early_probe] join 15 closed verdict=memory_refused` on q3 with a TEST config with a low stop fraction (`$R/runs/s6r/pressure/test_config_stop05.yaml`), and with the corrected demand q9 join 32 is refused at the 20 GB TEST config (demand 10.48 > headroom 6.32 GiB). Engine-level test added in c6: `test/cpp/operator/test_early_probe_memory_refusal.cpp` (`[early_probe][hash_join][gpu_execution]`, harness `mgpu_test_utils.hpp`, generated parquet 400k-row build / 8M-row probe, own single-GPU yaml with `downgrade_stop_fraction: 0.000001`): (1) refused: 0 activations, >= 1 closed, log line `verdict=memory_refused`, GPU result = DuckDB CPU with `all_joins` and with `off`; (2) control with the default stop fraction: activated, no refusal line. Mutation check (stop 0.6 in case 1) fails as expected.

### 6.3 Gates on the final head

**Per-commit build + own tests** (`$R/runs/s6v/bin/walk.sh`, one lock hold per build and per test run, targets `sirius_library sirius_unittest sirius_cuda_fault_test`, release; `$R/runs/s6v/walk.status`, logs `$R/runs/s6v/logs/walk_<n>_*.log`). Test spec grows with the series: 1 `[dynamic_filter][channel_lifecycle]`; 2 + `[dynamic_filter][publication_lifecycle]`; 3 + `[closure_wake]`; 4-9 + `[early_probe],[physical_concat]` (from 6 on this includes the engine-level refusal test).

```
1 97350d6c build=0 test=0 [All tests passed (400 assertions in 11 test cases)] 03:27:31 | feat(dynamic-filter): read channel and session terminal state without a lock
2 c110a38d build=0 test=0 [All tests passed (570 assertions in 19 test cases)] 03:49:12 | test(dynamic-filter): guarantee a finalized construction site leaves its session terminal
3 ccf72229 build=0 test=0 [All tests passed (610 assertions in 25 test cases)] 04:08:54 | feat(pipeline): request operators when a pipeline finishes
4 c4a3b398 build=0 test=0 [All tests passed (16035 assertions in 65 test cases)] 04:25:31 | feat(hash-join): decide Early Probe Activation and its Memory Admission
5 7c0fa8a3 build=0 test=0 [All tests passed (16084 assertions in 68 test cases)] 04:34:34 | feat(hash-join): find a probe side's Started Consumers and latch one early activation
6 eea0c79c build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:36:49 | feat(hash-join): activate the probe side early, off by default
7 95e385b5 build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:41:46 | feat(hash-join): activate the probe side early for joins that publish dynamic filters
8 ac375646 build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:43:23 | feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join
9 61ba7deb build=0 test=0 [All tests passed (40652 assertions in 84 test cases)] 04:43:52 | docs(hash-join): document Early Probe Activation
```

**Full suite** (`flock $R/machine.lock pixi run make test` in `$R/wt-s6-split`, log `$R/logs/s6v_make_test2.log`): make_test rc=0 04:52:35 head=61ba7deb

```
shard-0        exit 0      288s  All tests passed (2376104 assertions in 821 test cases)
shard-1        exit 0       65s  test cases:   820 |   819 passed | 1 failed as expected
shard-2        exit 0       87s  All tests passed (4351264 assertions in 820 test cases)
shard-3        exit 0      211s  All tests passed (35696592 assertions in 820 test cases)
shard-4        exit 0      142s  All tests passed (5483898 assertions in 820 test cases)
shard-5        exit 0       44s  All tests passed (126197 assertions in 820 test cases)
shard-6        exit 0      234s  All tests passed (1143185 assertions in 820 test cases)
shard-7        exit 0       68s  All tests passed (512850 assertions in 820 test cases)
context        exit 0       41s  All tests passed (51 assertions in 5 test cases)
cuda_fault     exit 0        2s  All tests passed (558 assertions in 8 test cases)
fault_mgpu     exit 0       25s  All tests passed (26152 assertions in 18 test cases)
multi_gpu      exit 0      147s  All tests passed (5738555 assertions in 166 test cases)
late_mat       exit 0       19s  All tests passed (818214 assertions in 167 test cases)
late_mat_fused exit 0        6s  All tests passed (117 assertions in 2 test cases)
```

**Sanitizers** (S6 tests incl. the adopted race tests and the engine-level test; spec `[early_probe],[closure_wake],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[physical_concat]`; logs `$R/runs/s6v/logs/{tsan,asan,lsan}_s6c.log`):

```
san run tsan '' rc=0 04:41:34 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/tsan_s6c.log reports=14
san run asan '' rc=0 04:42:04 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/asan_s6c.log reports=0
san run lsan '' rc=0 04:43:11 log=/opt/dlami/nvme/dfperf/runs/s6v/logs/lsan_s6c.log reports=0
tsan: All tests passed (40652 assertions in 84 test cases)
asan: All tests passed (40652 assertions in 84 test cases)
lsan (explicit leak check before quick_exit): All tests passed (40652 assertions in 84 test cases)
TSan report sites (racing access):
1 cucascade::exec::detail::bump_ticket(CUstream_st*, cudaError, void*)
      6 duckdb_je_base_alloc_edata
      7 tcache_bin_flush_impl_small
```

**pre-commit** on the S6 range: every hook passes on all files the two branches change (`pixi run pre-commit run --files <files of 3de4ff90..prod/s6>`), with `src/planner/sirius_plan_comparison_join.cpp` left out: its two unformatted hunks belong to #2570 (F4).

**Result identity and timing** (session `t2`, `$R/runs/s6v/`, tables `out/t2_*.md`): 22 TPC-H SF1000 queries, per query ONE lock hold with five fresh processes in the order all_joins, off, off, all_joins, base; all_joins / off = the same binary (`$R/wt-s6`) with `SET sirius_test_early_probe_activation` under `SIRIUS_ENABLE_TEST_OPTIONS=1`; base = `$R/wt-stack2` (3de4ff90). 1 warm + 8 hot per process, first hot dropped, 14 samples per arm, medians. Config `/home/ubuntu/sirius/specific_config.yaml` unmodified (md5 30cb0741). 110 processes, all rc 0. Results identical 22/22 in all three arms (q11 after sorting).

| q | off ms | all_joins ms | delta | % | base ms | all - base | result |
|---|---|---|---|---|---|---|---|
| 1 | 466.1 | 465.2 | -1.0 | -0.2 | 467.1 | -2.0 | same |
| 2 | 154.5 | 130.0 | -24.5 | -15.8 | 154.7 | -24.6 | same |
| 3 | 620.0 | 577.1 | -42.9 | -6.9 | 619.9 | -42.7 | same |
| 4 | 308.4 | 308.0 | -0.4 | -0.1 | 308.1 | -0.0 | same |
| 5 | 683.1 | 629.8 | -53.2 | -7.8 | 683.9 | -54.1 | same |
| 6 | 377.4 | 377.5 | +0.2 | +0.0 | 377.7 | -0.2 | same |
| 7 | 705.5 | 684.2 | -21.3 | -3.0 | 706.9 | -22.7 | same |
| 8 | 896.6 | 845.9 | -50.6 | -5.6 | 898.7 | -52.8 | same |
| 9 | 1420.8 | 1312.6 | -108.2 | -7.6 | 1418.9 | -106.3 | same |
| 10 | 880.9 | 874.6 | -6.3 | -0.7 | 882.1 | -7.5 | same |
| 11 | 176.2 | 174.9 | -1.2 | -0.7 | 177.3 | -2.3 | same |
| 12 | 688.6 | 681.9 | -6.7 | -1.0 | 687.9 | -6.0 | same |
| 13 | 1271.0 | 1272.1 | +1.1 | +0.1 | 1270.1 | +2.0 | same |
| 14 | 685.7 | 651.3 | -34.5 | -5.0 | 695.4 | -44.2 | same |
| 15 | 531.0 | 530.5 | -0.5 | -0.1 | 531.5 | -1.0 | same |
| 16 | 299.2 | 284.2 | -15.1 | -5.0 | 306.1 | -22.0 | same |
| 17 | 497.0 | 496.9 | -0.1 | -0.0 | 497.3 | -0.4 | same |
| 18 | 1099.0 | 1017.5 | -81.4 | -7.4 | 1094.6 | -77.1 | same |
| 19 | 867.2 | 867.4 | +0.2 | +0.0 | 867.3 | +0.1 | same |
| 20 | 770.7 | 767.9 | -2.9 | -0.4 | 770.4 | -2.5 | same |
| 21 | 1115.0 | 1055.4 | -59.6 | -5.3 | 1109.9 | -54.6 | same |
| 22 | 382.0 | 366.6 | -15.4 | -4.0 | 382.0 | -15.4 | same |
| sum | 14896 | 14372 | -524 | -3.52 | 14908 | -536 |  |


## 7. Awaiting human decision

Status of this section: written before the last code change. Option E below is IMPLEMENTED on the final head (an unreadable batch leaves the join armed; section 6.2, F1). The default mode is unchanged (`all_joins`). Nothing else in this section was acted on. Benchmark-config margin on the final head: the tightest admitted join is q9 join 32, demand 19.7 GiB against 46.4 GiB of headroom (the demand is higher than the 9.7 GiB of section 4.3 because batches a CONCAT task already holds are now counted, and charged as not resident).

### F5: what Memory Admission of Early Probe Activation covers under memory pressure

Default mode stays `all_joins` (decided). The question is how much of the gap below to close before merge, and how much to record as a known limit.

**The four gaps**

- (a) The rule sets aside the build's demand only. Early probe output is limited by ordinary reservations and downgrade.
- (b) Nothing is reserved. Several joins of one query, or joins of concurrent queries, are each admitted against the same free memory.
- (c) `data_batch::try_to_read_only` fails while the downgrade executor holds a batch during a spill copy. `early_probe_activation::memory_admitted` then returns false, which reads as `memory_refused`.
- (d) Repeated evaluation while refused. Removed by "a refusal is final".

**Interaction to decide with this (new):** with "a refusal is final", gap (c) changes from "refused on this pass, read again on the next" to "closed for good because one batch was locked for a moment". It costs speed only, never correctness, and only happens while a spill is running. See option E.

**Pressure evidence that exists (all TEST configs, never benchmark numbers)**

| source | config | what was compared | result |
|---|---|---|---|
| developer, `$R/runs/s6/out/pressure.md`, IMPL 4.4 | 20 / 16 / 12 / 11 / 10 GB per GPU | `all_joins` vs base binary (S6 absent), 3 iterations, 1 process per arm | 15/15 results equal; 150 activations, 0 refusals. OOM reschedule lines base -> all: q9@20 2 -> 10, q18@20 2 -> 0, q18@16 0 -> 6, all others 0 -> 0 (q14@10: 603 in both). Downgrade lines go both ways (q3@20 84 -> 62, q7@20 150 -> 260, q8@16 112 -> 606). Hot times equal or better with `all_joins` in every row but q18@16 (2.22 1.92 -> 2.39 1.96 s) |
| reviewer agent B, `$R/runs/s6r/stop05_*` | benchmark memory, `downgrade_stop_fraction: 0.05` | q3 `all_joins` vs `off`, same binary | join 15 `memory_refused` (demand 2.054 GiB) in every iteration; result equal to `off`; no hang |
| reviewer agent B, 12 / 16 / 20 GB `all_joins` vs `off` | - | - | **never run**: configs written (`$R/runs/s6r/pressure/test_config_{12g,16g,20g}.yaml`), no output directories |
| this note, `$R/runs/s6r/b20g_{allset,off}` | 20 GB per GPU | q9, q18; `all_joins` vs `off` by setting, same binary (the `$R/wt-s6` extension built 29 Nov 00:39, which already has "a refusal is final"); 1 cold + 2 hot iterations, 1 process per arm | below |

| q | arm | hot s (median) | OOM reschedule / OOM / downgrade lines | early probe | result |
|---|---|---|---|---|---|
| 9 | off | 1.92 2.25 (2.09) | 6 / 9 / 668 | - | 3c0ffa71 |
| 9 | all_joins | 2.00 1.84 (1.92) | 0 / 0 / 634 | 4 joins activated; join 32 `memory_refused` (demand 10.48 > headroom 6.32 GiB) in all 3 iterations | same |
| 18 | off | 2.36 2.49 (2.43) | 4 / 6 / 402 | - | 0143cbef |
| 18 | all_joins | 2.37 2.07 (2.22) | 4 / 6 / 334 | 3 joins activated, 0 refused | same |

What the data supports, and what it does not:

- Supported: under 10 - 20 GB caps every query finished with the base's / `off`'s result, and `all_joins` was not slower in any hot median but one (q18 at 16 GB, +0.1 s, n = 2).
- Supported: the OOM reschedule count is noise at this sample size. The same `off`-like arm gave 2 (developer, base) and 6 (here) on q9 at 20 GB; `all_joins` gave 10 (developer) and 0 (here). The developer's "10 vs 2" is not evidence of a regression, and "0 vs 6" is not evidence of an improvement.
- Changed since the developer's run: join 32 of q9 was admitted then (demand read as 3.49 GiB) and is refused now (10.48 GiB, since CONCAT-claimed batches are counted). The one join behind the "10 vs 2" worry is no longer activated early at 20 GB.
- Not measured at all: two or more queries running at once; any run where gap (b) or (c) was shown to bind (no log line tells them apart from an ordinary refusal or OOM retry); 12 and 16 GB with the current binary; more than 2 hot samples per arm.

**Options**

| | A. Keep the rule, document the limits | B. Shared ledger of admitted demand | C. Charge an estimate of early probe output | D. Default `filter_joins` |
|---|---|---|---|---|
| What changes | Nothing in code. `docs/super-sirius/memory-management.md` "Memory Admission of Early Probe Activation" already states (a) and (b); add (c) and the table above to `dynamic-filters-implementation-plan.md` as "validated by unit tests, one engine test and TEST-config runs only" | New small class (per-GPU atomic byte counters) owned by `SiriusContext` beside `dynamic_filter_stats`, passed through `op::memory_admission_spaces` into `early_probe_activation::wiring`. `memory_admitted` tests `used + ledger + demand <= stop` and adds `demand` on admission; the join subtracts it when its last hash table is built or it finalizes (`sirius_physical_hash_join`). Owned by the context, it covers concurrent queries too; owned by the query, only one query | `memory_admitted` adds a probe-side term to `demand`. Needs a size for the probe side at Build Layout Completion: planner cardinality x row width from `sirius_plan_comparison_join.cpp`, since measured ratios (`estimate_port_total_input_bytes`) do not exist yet at that point | `sirius_config.hpp`: `early_probe = filter_joins`; docs; benchmark tables re-measured |
| Size | docs only | about 150 lines + unit tests; no new lock | about 200 lines + a new planner-to-join value; tuning | 1 line + docs |
| Runtime cost | none | 1 atomic add per admitted join, 1 subtract per join | none at run time | gives up the gain of joins without a Publication Plan (design Q1: about 190 of 500 ms of the suite gain) |
| Risk | (b) stays open: N joins can each pass against the same headroom, then rely on downgrade / OOM retry. Seen to be survivable, not shown to be cheap with concurrent queries | Counts demand twice while a build is in progress (bytes already in `used` stay in the ledger until release), so it refuses more than needed: fewer early activations under pressure, none lost without pressure. A missed release would refuse every later join, so the release must sit in the join's teardown path | Estimates are planner numbers: an overestimate refuses joins on the benchmark config and loses the measured gain; an underestimate protects nothing. Design 6.2 rejected this for that reason | Removes the joins whose gain rests only on this rule; does not fix (a) - (c) for joins with a filter |
| What the pressure data says | Consistent with A: no wrong result, no hang, no slower median at 20 GB, refusal works in an engine run | (b) is visible in the logs but not shown to cost anything: joins of one query were admitted with summed demand above the smallest headroom logged (developer q9@20: 6.76 vs 4.19 GiB, the run with 10 reschedule lines; q3@12: 6.04 vs 5.84 GiB), and those runs returned the same result at equal or better time. Headroom is read at different moments per join, so these sums overstate the overlap. Concurrent queries, where B matters most, were never run | No measurement shows early probe output causing a loss: downgrade lines were lower with `all_joins` in both same-binary rows here (634 vs 668, 334 vs 402); against the base binary they went both ways | Not supported: `all_joins` was as fast or faster than `off` under pressure in both queries |

**E (independent of A - D, small): an unreadable batch should not be a final refusal.** In `early_probe_activation::memory_admitted`, when `try_to_read_only` fails, either charge the batch from a size that needs no lock (as CONCAT-claimed batches already are, through `sirius_physical_concat::claimed_input_bytes`) or return "not decided" so the join stays armed for the next request. About 20 lines + one unit test. Without it, "a refusal is final" turns a spill copy that happens to overlap the single evaluation into a lost activation; this is a speed loss under pressure only.

**Recommendation**

1. Merge with A + E: keep `all_joins`, state (a) - (c) and the evidence table in the docs, and fix the unreadable-batch case so that "final" applies to real refusals only.
2. Open B as a follow-up issue, context-owned, gated on a measurement that shows it matters: 2 concurrent streams of q9 + q18 at the 20 GB TEST config, `all_joins` vs `off`, at least 5 hot samples per arm, counting OOM reschedules and wall time. Do B if `all_joins` loses there; close the issue if it does not.
3. Not C (no usable estimate at decision time). Not D (the data does not ask for it, and the default is decided).

**Decision needed:** accept 1 and 2, or require B before merge.

## 8. Not done / left open by this resolution

- Timed binary: built from the tree of d1f300b7; the final head 61ba7deb differs from it by one test-only edit (`test_dynamic_filter_publisher.cpp`, 2 lines: a stale read in an adopted race test). `src/` is identical. Unit suite, per-commit walk and sanitizers ran on 61ba7deb itself.
- `request_on_pipeline_close` has no debug check for "before the query starts" (F7, second half).
- Consumer / Construction Site operator kinds stay hard-coded in `early_probe_activation.cpp` (F6, second half).
- Follow-ups outside S6: clang sanitizer presets do not build at the base; `std::quick_exit` in `unittest.cpp` skips LeakSanitizer; TSan reports inside DuckDB's jemalloc and `cucascade::exec` `bump_ticket` in engine-level test processes; #2570: two unformatted hunks in `sirius_plan_comparison_join.cpp`.
- Pressure behaviour of `all_joins` with concurrent queries was not measured (section 7).
- Leftover local branches / worktrees that can be deleted: `wip/s6-final-tree`, `wip/s6-tests` (`$R/wt-s6-tests`), `san/s6` (`$R/wt-review-s6-tsan`), `$R/wt-s6-enginetest`, `split/s6`.

## 9. Round 2: memory reading (2026-11-29; answers findings 1-3 of REVIEW_S6_PR_agentB.md)

Status: source, tests, docs, history fold and the TEST-config stability runs are done. **Gates: pending** (see 9.8).

### 9.1 New heads

| Branch | Round 1 (kept as `<branch>-round1`) | Round 2 |
|---|---|---|
| `prod/s6` | 61ba7deb | f8be56a3 |
| `prod/s6-contract-2570` | c110a38d | c110a38d (unchanged: commits 1-3 of the series are byte-identical) |

Series on 3de4ff90: 97350d6c, c110a38d, ccf72229 (kept), then 710c40e4 (c4), bfd90a56 (c5), 3e1a4256 (c6), 8e53222e (c7), 5c779541 (c8), f8be56a3 (c9). Author and committer of every commit = Kevin Kristensen <kkristensen@nvidia.com>, no trailer, nothing pushed. The tested working tree is kept as `wip/s6-r2-tested-tree` (tree 2e356036); `git diff wip/s6-r2-tested-tree prod/s6` is empty. `src/op/sirius_physical_concat.{hpp,cpp}` and `test/cpp/operator/test_physical_concat.cpp` have no diff against 3de4ff90. Messages of c4, c5 and c9 were reworded (they named `charge_build_batch`, the CONCAT's claimed bytes and the repeated reading). The PARTITION routing record and its tests live in c5, the commit that first reads it.

### 9.2 Cause of finding 1 (demand of one join varies, 12g q3 join 15: 5.897 admitted vs 11.872 / 11.793 refused) -- MEASURED

Reproduced on round-1 head 61ba7deb + a debug patch (`runs/s6m/out/debug_patch_round2.diff`, logs `runs/s6m/dbg12g_allset/`): 4 of 5 iterations differ.

- Not the layout: always 4 partitions, placement [0->0, 1->1, 2->2, 3->3].
- Every reading saw the same repository: 16 batches, 8.218 GiB, all GPU-resident, gone=0 locked=0 nodata=0.
- In the readings that came out twice as high, `claimed_input_bytes` additionally reported 2.054 GiB = the whole group of partition 0. The build CONCAT was inside its claim: bytes already recorded, batches not yet popped. The reading listed the repository first and then blocked on the CONCAT's mutex until the claim was over, so that group was charged in both places (2x as resident in the repository + 3x as claimed). 11.872 - 3 x 2.054 = 5.71 = the single count.
- The smaller spread (5.36 .. 5.90) was residency: a batch resident on another GPU than its partition's was charged a landing, one resident on its own GPU was not.

So the round-1 demand depended on the moment of the reading (double count) and on where idle batches happened to sit (residency).

### 9.3 Cause of finding 2 (12g q18 join 17 activated with demand 0.000, 5/5) -- MEASURED

Not a skipped batch: gone=0 locked=0 nodata=0, repository empty, nothing claimed by the CONCAT, used=0.000 on all 4 GPUs. The GPU query had already failed: `task 101 (original task 1) exceeded 100 retries at operator index 0 -- terminating query: OOM at operator PARTITION` and `Error executing query` are logged in the same millisecond as each activation line (5 errors, 5 activations), and no PARTITION sink ran in the whole log (0 debug sink lines; q3 has 305). The failed task still counts as completed, so the build PARTITION's pipeline is marked finished with nothing routed. `is_pipeline_finished()` was read as Build Layout Completion, the build looked empty, the demand was 0. (The 17 s runtime is the CPU fallback.)

Consequence: Build Layout Completion has to mean "the build PARTITION routed every input it claimed", not "its pipeline finished".

### 9.4 The rule now, in plain words

- The build PARTITION keeps a **routing record** (`sirius_physical_partition::routing_record`, guarded by its own mutex): how many inputs its tasks claimed, how many of them have their whole output deposited, and the decoded bytes deposited into each partition. The bytes are added in `sink` before the batches are pushed downstream, the "routed" count after all pushes.
- **Build Layout Completion** = the build PARTITION's pipeline has finished AND claimed inputs == routed inputs. A pipeline that finished because the query failed stays `build_layout_pending` for good.
- **Build-Progress Demand of GPU g** = 3 x the bytes routed to the partitions placed on g (1 landing + 2 copies: concatenated output, hash table with working set); an unpinned partition is charged to every GPU.
- **Residency is not read.** A build batch waiting for its CONCAT is idle repository data, the first thing the downgrade executor spills, so where it sits at the reading is not a fact the build can rely on. Bytes that are on the GPU are also in `used`, so the rule over-counts by at most the build bytes that GPU holds at the reading; it never under-counts.
- **One reading per join**, at the first request that finds every other condition true. It reads no batch, no repository and no CONCAT state, so what happened to a batch after its deposit (claimed by the CONCAT, moved to host memory, locked by a writer) cannot change it. A refusal is final. The "writer holds a batch -> repeat" path, `claimed_input_bytes` and the CONCAT `pull_plan` change are gone (CONCAT back to base).
- A routed batch whose size cannot be read is recorded as the largest size (saturating), which no GPU admits.

Why claims == sinks on a healthy query (by reading the code, and MEASURED in 9.7): PARTITION is always its own single-operator pipeline (`sirius_physical_partition::build_pipelines`); the task creator calls `get_next_task_input_data` once per task and gets null when there is no batch; `execute` never returns null, so every task that completes calls `sink` exactly once; OOM retries reuse the claimed input.

### 9.5 Finding 3 (log line mixed two GPUs) -- fixed

The line printed the largest demand of any GPU next to the smallest headroom of any GPU, clamped at 0, so the two numbers could belong to different GPUs and did not show the rule. Now: `... pending_channels=N gpu=<id> demand_gib=X headroom_gib=Y`, the reading on the deciding GPU (`deciding_gpu`: the one with the least `stop - used - demand`, first of equals). `headroom_gib` = `stop - used` of that GPU, signed. The join was admitted exactly when `demand_gib <= headroom_gib` on that line. `gpu=-1` and zeros when Memory Admission was never read or the query has no GPU.

### 9.6 Changes relative to the handoff's uncompiled draft, and tests

Source changes to the draft (design unchanged):
- `bind_early_probe`: designator order (compile error).
- `sink`: a null batch pointer is now recorded as the largest size like a batch without data (the draft counted it as 0); the comment no longer claims that no other thread can hold the batch.
- `early_probe_activation`: `deciding_reading` moved out of `measurement` (one documentation form per struct), default `gpu_id = -1`.
- Found while testing: cuCascade refuses a batch without data (`data_batch::make` / `set_data` throw) and a repository refuses a null batch. An "unsized routed batch" therefore cannot be deposited at all: `sink` records the saturated bytes, the push throws, and the input stays unrouted. The saturation path is kept as a guard and is pinned at the PARTITION level only.

Tests (S6 selection + `[physical_partition]`, on the tested tree: **43015 assertions in 144 test cases, all passed**, `runs/s6m/logs/r2_tests2.log`; runner `runs/s6m/bin/s6tests.sh`):
- `test_early_probe_activation.cpp`
  - `charge_build_bytes ...`: pinned, sums, unpinned, GPU outside the query, zero bytes, saturation.
  - `deciding_gpu ...`: least room, moved by demand, first of equals, GPUs over their demand, GPU above its threshold, no GPU, and "admitted exactly when the deciding GPU can hold its demand" against `admits_build_progress`.
  - `Memory Admission sets aside three times the bytes the build PARTITION routed` (build data goes through the real `sirius_physical_partition::sink`): the verdict turns at exactly 3 x bytes (admits) / 3 x bytes - 1 (refuses) in each of four states of the batch: waiting in the repository, claimed by the build CONCAT, moved to host memory, held by a writer (pin: determinism); two batches add up; an output that could not be deposited, and a finished pipeline with a claimed input that was never routed, stay `build_layout_pending` and are not activated (pin: never zero by accident; the second is the failed query of finding 2); a build that claimed and routed nothing is admitted with room 0 (the legitimate empty build); a refusal is final; without a GPU.
  - `the [early_probe] line reports the Memory Admission reading of the deciding GPU`: refusal, activation, negative headroom, `gpu=-1` when never read.
- `test_physical_partition.cpp`, tag `[routing_record]`: hash layout records each destination's decoded bytes, unchanged after the consumer claims the batches and after a batch moves to host; broadcast and one-partition layouts record the batch under every destination; a claim without sink leaves `input_routed()` false, an undepositable output is not recorded; a batch that cannot be sized saturates its destination and leaves its input unrouted.
- Engine-level `test_early_probe_memory_refusal.cpp` (real query refused / activated) passes unchanged.

Docs: `memory-management.md` (formula, source of the bytes, residency, failed query, log line), `task-creator.md` (condition table, locks, log line), `operators.md` (PARTITION routing record), `GLOSSARY.md` (Build-Progress Demand).

### 9.7 Stability on the TEST configs (not benchmark numbers) -- MEASURED

Binary: full build of prod/s6 f8be56a3 + the temporary uncommitted logging patch `runs/s6m/out/debug_patch_r2_stability.diff` (two read-only `[early_probe_dbg]` lines). all_joins arm, 5 iterations per process, 9 processes rc=0. Full table with every field: `runs/s6m/out/stability.md` (script `runs/s6m/bin/stab_table.py`). Cell = verdict (A activated / C closed), deciding GPU, `demand_gib/headroom_gib`. "routed" = total GiB in the routing record (claimed/routed inputs).

| cfg | q | join | routed GiB (claimed/routed) | stable | iter 1 | iter 2 | iter 3 | iter 4 | iter 5 |
|---|---|---|---|---|---|---|---|---|---|
| 12g | 3 | 8 | 0.447 (1/1) | yes | A g0 0.335/6.538 | A g1 0.335/6.538 | A g2 0.335/6.538 | A g3 0.335/6.538 | A g0 0.335/6.538 |
| 12g | 3 | 15 | 8.218 (4/4) | yes | C g3 6.163/5.842 | C g0 6.163/5.842 | C g1 6.163/5.842 | C g2 6.163/5.842 | C g3 6.163/5.842 |
| 12g | 9 | 9 | 0.000 (1/1) | yes | A g2 0.000/2.980 | A g2 0.000/2.980 | A g2 0.000/2.980 | A g2 0.000/2.980 | A g2 0.000/2.980 |
| 12g | 9 | 19 | 0.162 (3/3) | yes | A g1 0.121/2.819 | A g2 0.121/2.818 | A g0 0.121/2.819 | A g0 0.121/2.818 | A g0 0.121/2.819 |
| 12g | 9 | 22 | 0.562 (1/1) | yes | A g2 0.421/2.840 | A g2 0.421/2.980 | A g0 0.421/2.840 | A g1 0.421/2.840 | A g0 0.421/2.840 |
| 12g | 9 | 29 | 3.739 (4/4) | yes | C g1 2.804/2.718 | C g2 2.804/2.717 | A g3 2.804/3.649 | C g0 2.804/2.718 | A g3 2.804/3.649 |
| 12g | 9 | 32 | 13.970 (5/5) | yes | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 |
| 12g | 18 | 17 | 0 (1/0) | yes | held pending, no line | held pending, no line | held pending, no line | held pending, no line | held pending, no line |
| 16g | 3 | 8 | 0.447 (1/1) | yes | A g0 0.335/8.773 | A g1 0.335/8.773 | A g2 0.335/8.773 | A g0 0.335/8.773 | A g1 0.335/8.773 |
| 16g | 3 | 15 | 8.218 (4/4) | yes | A g3 6.163/8.077 | A g0 6.163/8.077 | A g1 6.163/8.077 | A g3 6.163/8.077 | A g0 6.163/8.077 |
| 16g | 9 | 9 | 0.000 (1/1) | yes | A g2 0.000/5.215 | A g2 0.000/5.215 | A g2 0.000/5.215 | A g2 0.000/5.215 | A g2 0.000/5.215 |
| 16g | 9 | 19 | 0.162 (3/3) | yes | A g1 0.121/5.054 | A g2 0.121/5.053 | A g1 0.121/5.054 | A g2 0.121/5.053 | A g1 0.121/5.054 |
| 16g | 9 | 22 | 0.562 (1/1) | yes | A g2 0.421/5.075 | A g2 0.421/5.215 | A g2 0.421/5.075 | A g2 0.421/5.215 | A g2 0.421/5.075 |
| 16g | 9 | 29 | 3.739 (4/4) | yes | A g1 2.804/4.953 | A g2 2.804/4.953 | A g1 2.804/4.953 | A g2 2.804/4.953 | A g1 2.804/4.953 |
| 16g | 9 | 32 | 13.970 (5/5) | yes | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 | C build_layout_pending ev=0 |
| 16g | 18 | 14 | 0.002 (36/36) | yes | A g1 0.001/8.939 | A g3 0.001/8.939 | A g0 0.001/8.939 | A g2 0.001/8.939 | A g3 0.001/8.939 |
| 16g | 18 | 17 | 4.191 (1/1) | yes | A g0 3.143/4.750 | A g0 3.143/4.750 | A g3 3.143/4.750 | A g1 3.143/4.750 | A g0 3.143/4.750 |
| 16g | 18 | 24 | 0.009 (4/4) | yes | A g0 0.007/8.936 | A g0 0.007/8.936 | A g0 0.007/8.936 | A g0 0.007/8.936 | A g0 0.007/8.936 |
| 20g | 3 | 8 | 0.447 (1/1) | yes | A g0 0.335/11.008 | A g1 0.335/11.008 | A g2 0.335/11.008 | A g3 0.335/11.008 | A g0 0.335/11.008 |
| 20g | 3 | 15 | 8.218 (4/4) | yes | A g3 6.163/10.313 | A g0 6.163/10.313 | A g1 6.163/10.313 | A g2 6.163/10.313 | A g3 6.163/10.313 |
| 20g | 9 | 9 | 0.000 (1/1) | yes | A g1 0.000/7.683 | A g1 0.000/7.683 | A g1 0.000/7.683 | A g1 0.000/7.683 | A g1 0.000/7.683 |
| 20g | 9 | 19 | 0.162 (3/3) | yes | A g1 0.121/7.521 | A g3 0.121/7.521 | A g0 0.121/7.522 | A g2 0.121/7.522 | A g3 0.121/7.521 |
| 20g | 9 | 22 | 0.562 (1/1) | yes | A g2 0.421/7.543 | A g0 0.421/7.543 | A g1 0.421/7.543 | A g3 0.421/7.543 | A g0 0.421/7.543 |
| 20g | 9 | 29 | 3.739 (4/4) | yes | A g1 2.804/7.421 | A g3 2.804/7.421 | A g0 2.804/7.421 | A g2 2.804/7.421 | A g3 2.804/7.421 |
| 20g | 9 | 32 | 13.970 (5/5) | yes | C g0 10.477/6.323 | C g2 10.477/6.323 | C g3 10.478/6.323 | C g1 10.478/6.323 | C g2 10.477/6.323 |
| 20g | 18 | 14 | 0.002 (36/36) | yes | A g0 0.001/11.174 | A g3 0.001/11.174 | A g1 0.001/11.174 | A g1 0.001/11.174 | A g1 0.001/11.174 |
| 20g | 18 | 17 | 4.191 (1/1) | yes | A g0 3.143/6.985 | A g3 3.143/6.985 | A g3 3.143/6.985 | A g3 3.143/6.985 | A g3 3.143/6.985 |
| 20g | 18 | 24 | 0.009 (4/4) | yes | A g0 0.007/11.171 | A g0 0.007/11.171 | A g0 0.007/11.171 | A g0 0.007/11.171 | A g0 0.007/11.171 |

What the table shows:
- **Demand is stable.** For every join the demand of a given GPU is byte-identical in all 5 iterations (raw bytes from the debug line), and the routed total is identical. 12g q3 join 15: 6.163 in 5/5 (round 1: 5.897 .. 11.872). The printed number of q18 join 17 (3.143) and 20g q9 join 32 (10.477 / 10.478) moves in the 4th digit when a different GPU decides: hash partitions are not exactly equal (join 32: 11,249,315,280 .. 11,250,543,960 bytes on GPUs 2 .. 1), and the same GPU always shows the same bytes. Not a defect of the rule.
- **Config-independent where the build is the same**: q3 join 15 = 6,617,709,630 bytes at 12g, 16g and 20g; q9 join 29 = 3,010,639,326 at all three; q18 join 17 equal per GPU at 16g and 20g. q9 join 32 has 15 partitions at 12g/16g (not BUILD_PROBE, never evaluated, `ev=0`) and 4 at 20g; its routed total is 15,000,000,000 everywhere.
- **Verdicts follow usage, as intended**: 12g q9 join 29 is refused 3/5 and admitted 2/5 with the same demand 2.804, because the deciding GPU's headroom is 2.718 or 3.649. Every line satisfies "admitted iff demand <= headroom".
- **12g q18** (GPU query fails 5/5 with `OOM at operator PARTITION`): join 17 is evaluated after its pipeline finished, finds claimed=1 routed=0, stays `build_layout_pending` and is **not activated** (round 1: activated with demand 0.000, 5/5). Deviation from the expectation in the handoff: there is **no** `closed verdict=build_layout_pending` line, because the operators of a failed query are never finalized, so the join never leaves the armed state and nothing is logged. Evidence is the temporary debug line (10 lines `join 17 pipeline finished but claimed=1 routed=0`). Not changed: logging at teardown would be a new mechanism.
- **No activation with demand 0 for a build that routed bytes**: checked on raw bytes for every activation, none. q9 join 9 prints `demand_gib=0.000` because its build is 1,940 bytes (demand 1,455 bytes).
- claimed inputs == routed inputs on every healthy query (36/36, 5/5, 4/4, ...): the stricter Build Layout Completion held back no join of a healthy query here; the only join it held is the failed 12g q18.

Confirmation on the committed tree (clean full build of f8be56a3, `r2_fullbuild_clean` rc=0, no debug lines; `runs/s6m/r2_12g_allset/`): 12g q3 join 8 = 0.335 and join 15 = 6.163 refused in 5/5, identical to the debug pass; 12g q18 fails 5/5 and logs no `[early_probe]` line (no activation). 16g and 20g were not repeated on the clean binary.

### 9.8 Gates: pending

Not run for the round-2 head (another agent): per-commit build + own tests for both branches, full `pixi run make test`, pre-commit on the S6 files (only the clang-format hook was run on the changed files), TSan + ASan on the S6 test sets, identity 22/22 against the base binary, timing all_joins vs off (last figure: -524 ms). For c4, c5 and c6 only the touched translation units were checked with `-fsyntax-only` (`runs/s6m/logs/r2_syntax_*.log`).

## 10. Round 3 (2026-11-29; answers REVIEW_S6_PR_R2.md; rebased onto the restructured stack; all gates)

### 10.1 Heads and base

| Branch | Round 2 (kept as `<branch>-round2`) | Round 3 |
|---|---|---|
| `prod/s6` | f8be56a3 (9 commits on 3de4ff90) | **cb764adc** (10 commits on 6a613171) |
| `prod/s6-contract-2570` | c110a38d | **2c311135** (same two commits, rebased) |

Base used: `prod/stack3-2570-on-xfer` **6a613171be5f24a3f3c78ae0ead59a63fb6a44a6**. The 9 round-2 commits rebased onto it without a conflict (`git rebase --onto 6a613171 3de4ff90 prod/s6`) and needed no adaptation: S6 touches none of the names the transfer PR replaced (`publication_route`, `finish_impl`, the host-OR workers). One-to-one commits, plus the one new commit F3 asks for. Author and committer of every commit = identity of `pr2570`, no trailer, no fixup commit. Trailing blank lines that the earlier fold tools had left in the commit messages are removed.

Series (oldest first):

- `c87d40b3 feat(dynamic-filter): read channel and session terminal state without a lock`
- `2c311135 test(dynamic-filter): guarantee a finalized construction site leaves its session terminal`
- `f162e66c feat(pipeline): request operators when a pipeline finishes`
- `1110c507 feat(partition): record the bytes and rows a PARTITION's tasks routed`
- `08e99acd feat(hash-join): decide Early Probe Activation and its Memory Admission`
- `7e919a6d feat(hash-join): find a probe side's Started Consumers and latch one early activation`
- `4a69fad7 feat(hash-join): activate the probe side early, off by default`
- `a7d1a356 feat(hash-join): activate the probe side early for joins that publish dynamic filters`
- `26c65c57 feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join`
- `cb764adc docs(hash-join): document Early Probe Activation`

How the history was made (reproducible): `runs/s6r3/bin/split_record.sh` inserts the routing-record commit (the three PARTITION files as of the old "Started Consumers" commit) after the Closure Wake commit, all later trees unchanged; `runs/s6r3/bin/fold.py wip/s6-r3-split wip/s6-r3-tested-tree <branch> runs/s6r3/fold.json` then folds the round-3 changes into the commits that own the text (per file 3-way; hand overrides only for the interim `@file` comment of `early_probe_activation.hpp` in two commits, `runs/s6r3/ovr/`). The folded tip is asserted equal to the tested tree `wip/s6-r3-tested-tree`.

Worktrees: `$R/wt-s6` (prod/s6, full build = the timed binary), `$R/wt-s6-split` (per-commit walk, full suite), `$R/wt-review-s6-tsan` (branch `san/s6-r3` = head + the 2 san-only commits), `$R/wt-review-s6-r2` (detached head + the temporary `[r3_dbg]` logging `runs/s6r3/out/r3dbg_patch.diff`, used for the charge validation only; the reviewer's uncommitted lines are saved in `runs/s6r3/out/review_r2_worktree_uncommitted_backup.diff`). Scripts, logs, tables: `$R/runs/s6r3/{bin,logs,out}`.

### 10.2 Per finding

**F1 (P2) the 3x charge under-counted narrow builds. FIXED: the charge is now the engine's own cost model of a BUILD_PROBE build, applied to the bytes and rows really routed.**

- How the build's GPU need arises (read from the code): (1) the partition's batches land on the GPU, `bytes`; (2) the build CONCAT writes them into one table of the same size and then releases them, `2 x bytes` while it runs (`sirius_physical_concat::execute`: one concatenation per partition; a partition of a single batch is forwarded without a copy); (3) `sirius_physical_hash_join::execute` builds one of `cudf::hash_join`, `cudf::distinct_hash_join`, `cudf::filtered_join` over that table and keeps table and build batch in the partition's slot, `bytes + rows x 16`. MARK joins (three tables) are not eligible for Early Probe Activation, so one table per row is the case to cover.
- The charge: `build_partition_demand(bytes, rows) = bytes + max(bytes, rows x config::BUILD_PROBE_HASH_TABLE_BYTES_PER_ROW)` per partition (`src/op/early_probe_activation.hpp`), summed per GPU by `charge_build_partition`. `build_copies` and `charge_build_bytes` are gone. The 16 is not a second copy: it is the constant `compute_hash_join_partition_strategy` uses to select BUILD_PROBE. The hash-table cap (`max_build_hash_table_bytes`) is not used: the cap bounds a per-GPU average and does not bound hash skew, while the record has each partition's own rows, so nothing has to be capped.
- The routing record therefore carries rows as well as bytes: `routing_record::destinations` is a vector of `routed_total{bytes, rows}`. A batch whose rows cannot be read (a representation `representation_num_rows` does not know) counts as the largest value, like an unreadable size, so its join is refused.
- "Never too low": the absolute sentence is deleted from the header and from `memory-management.md`. What they state instead, and what holds: the charge is never below the engine's cost model for the build, i.e. `max(2 x bytes, bytes + rows x 16)` with the real bytes and rows of every partition. What that model leaves out is named in both places: the slots cuDF adds when it rounds a hash table's capacity (the constant's own comment in `sirius_config.hpp` says "capacity rounding and auxiliary allocations are excluded"; measured: 512 B to 1 KiB on a table of a few rows, see the table below), and a key column that `prepare_join_keys` restores from a compressed carrier and the slot keeps beside its hash table (`built_table_cast_columns`; did not occur on any of the 55 benchmark joins). See 10.5 for the decision this leaves open.
- Not grossly too high: for a build that stays on the GPU and has no STRING column the charge equals the measured need (ratio 1.00); see the table.
- Tests: `build_partition_demand ...` (narrow / equal / wide / empty / saturation), `charge_build_partition ...`; "Memory Admission sets aside what the routed build needs until its hash table is built" runs every engine-free Memory Admission case for a 4 B/row, an 8 B/row and a 32 B/row build and turns the verdict at exactly `max(2 x bytes, bytes + rows x 16)` and one byte below it (this is the regression test the review proposed, in all four fates of the batch). Mutant check by construction: the old 3x passes only the 8 B/row shape.

**F2 (P3) after a host round trip the build table is 4 B/row larger than the routed bytes. CAUSE ESTABLISHED; the record now holds the size after the round trip.**

- Cause (measured, then read in the code). Temporary per-column logging at the PARTITION sink and at the hash-table build (`runs/s6r3/bin/apply_f2dbg.py`, 15g TEST config, q9; log `runs/s6r2/r3f2_15g/`): the difference is exactly `4 x (rows + 1)` bytes per STRING column, and zero for builds without one. q9 join 22 (INT32 + STRING, 10,000,000 rows): 150,794,964 B at the sink and on the partition that never left the GPU, 190,794,968 B on the three partitions that came back from host memory; 190,794,968 - 150,794,964 = 40,000,004 = 4 x 10,000,001. q9 join 29 (43,481,836 rows, one STRING column): 1,177,473,778 - 1,003,546,430 = 173,927,348 = 4 x 43,481,837. q9 join 19 (one INT32 column): equal. The code: cuCascade's host-to-GPU conversion rebuilds a STRING column with 64-bit offsets (`cucascade/src/cudf/representation_converter_builtins.cpp`, `reconstruct_column`: the INT32 offsets child is cast to INT64; the disk-to-GPU path does the same, with the comment "cudf 26.06+ requires INT64 offsets"). So it is not two tiers reporting one batch differently: the batch really is larger on the GPU after the trip (and both offset buffers exist for a moment during the cast). The reviewer's "one 4-byte-per-row column represented more compactly before the trip" is the 32-bit offsets child.
- Fix: record the right size. `sirius::landed_size_in_bytes(representation)` (`src/data/data_batch_utils.{hpp,cpp}`) = `get_uncompressed_data_size_in_bytes()` plus 4 bytes for every 32-bit STRING offset the representation has (GPU table, host table or disk table; nested columns included). `sirius_physical_partition::sink` records that as the batch's bytes. Property: the record holds the size the batch has on a GPU after a move to host memory and back, which is at least its size before.
- Why not "make `get_uncompressed_data_size_in_bytes()` agree across tiers" (the review's cheapest route): the tiers do agree; the widening happens in the conversion. Removing the widening is a cuCascade change (a submodule, and by its comment a cuDF requirement), outside this PR. CONCAT's group sizing reads the same decoded size and is untouched.
- Cost of the choice: a build with STRING columns that never leaves the GPU is charged 4 B per row and STRING column that it does not use (charge / need up to 1.29 on the benchmark, table below). That is the stated principle of the rule (residency is not a fact the build can rely on) applied to the size as well.
- Evidence after the fix (instrumented head, 15g TEST config, `python3 runs/s6r3/bin/charge_table.py v15g`): q9 join 22 recorded 190,794,968 B on all four partitions, built 150,794,964 (not spilled) or 190,794,968 (spilled): never below, equal after the trip; join 29 recorded 1,177,473,802, built 1,177,473,778 after the trip (24 B above: one extra offset per routed batch). Charge / need on the spilled partitions: 1.00 (+0 B and +48 B).
- Tests: `the routing record counts a STRING column as it is after a move to host memory and back` (`test_physical_partition.cpp`): the recorded bytes are the decoded bytes + 4 per offset, and after a real move to host and back the batch's decoded size equals what was recorded. The test fails if cuCascade stops widening, which is the signal to drop the term.

**T1 (P3) no concurrent test of the record; "record before deposit" pinned only through an error path. ADOPTED + a deterministic ordering test.**

- `concurrent deposits keep the routing record exact and never behind the repository` (`test_physical_partition.cpp`, `[physical_partition][routing_record][concurrent]`): the reviewer's probe P1 (8 threads x 40 execute + sink rounds over a 4-way hash layout, a reader that compares the repository with the record), rewritten on the PR's fixture, rows checked as well as bytes. In the commit that introduces the record.
- `a hint racing the build PARTITION's deposits never decides on a partial build` (`test_early_probe_activation_races.cpp`, `[early_probe][race]`): probe P2 (48 claimed inputs, 4 depositing threads, 2 threads asking the join's hint, room = the build's demand or one byte less, pipeline seen finished before or after the deposits). It needs the join's hint, which does not exist in the record's commit, so it sits in the commit that adds the hint ("activate the probe side early, off by default"), next to the other race tests.
- New, deterministic, for mutant M3 (bytes recorded after the deposit): `a batch's size is in the routing record before the batch is deposited, its input after`: a CONCAT whose `on_input_batch_pushed` hook (called before the batch enters the repository) reads `routing()` and must already see the batch's bytes and rows, with `routed_inputs` still 0. In the record's commit.
- TSan: both race tests in the sanitizer selection, plus 3 more repetitions of `[routing_record][concurrent],[early_probe][race]`: pass 3/3 (7 cases, 24471 assertions each); reports 0 / 1 / 1, both inside DuckDB's bundled jemalloc.

**F3 (P3) commit structure. DONE.** The routing record is its own commit, `feat(partition): record the bytes and rows a PARTITION's tasks routed`, placed after the Closure Wake and before the hash-join commits (first use two commits later). It holds `sirius_physical_partition.{hpp,cpp}`, `landed_size_in_bytes` and all `[routing_record]` tests; the "Started Consumers and latch" commit no longer touches PARTITION. CONCAT is still identical to the base (`git diff 6a613171 prod/s6 -- src/op/sirius_physical_concat.* test/cpp/operator/test_physical_concat.cpp` is empty). Every commit builds and passes its tests: 10.3.

**"A failed query leaves a join armed and nothing is logged": LEFT AS IS, documented.** A DEBUG line at teardown is not trivial and clean: `early_probe_activation` has no teardown hook (a failed query never calls `finalize_operator`), so the line would need a destructor on a class that otherwise follows the rule of zero (and then the other four special members), or a destructor on `sirius_physical_hash_join`, for one debug line. The failure itself is logged by the query, the armed object owns nothing, and the next query starts clean (round-2 review, question 4). `task-creator.md` now says that such a join logs no `[early_probe]` line.

**N1 / N2 (nits): not changed.** `routing_record` keeps `input_routed()`; the record is copied once per evaluation after the pipeline finished (evaluations <= 2 in every log).

**Charge against measured need, all 55 benchmark joins** (instrumented copy of the head, benchmark config, mode all_joins, second of 2 iterations; `python3 runs/s6r3/bin/charge_table.py v22`, full table `runs/s6r3/out/charge_table.md`). need(partition) = max(2 x bytes of the batch the join built on, those bytes + bytes its build task's stream kept for the hash table); per join the partition with the smallest charge - need is shown. 170 partitions; recorded rows == built rows and recorded bytes >= built bytes on every one.

- **charge >= need - 1008 B on all 55 joins (170 partitions).** The charge is below the measured need on 35 joins, by 272 to 1008 bytes each, never more: that is cuDF's capacity rounding (the measured tables are 16 x rows plus up to 1008 bytes), the term the engine's constant excludes. Strictly "charge >= need" therefore does NOT hold to the byte; it holds to within 1 KiB per hash table. Making it strict needs a rounding allowance that exists nowhere in the engine; not invented here (10.5).
- charge / need: **1.00** on 22 joins (every build of more than a few thousand rows without a STRING column, 4 B/row to 32 B/row, incl. the 7 joins the 3x rule under-counted: q3 j8, q8 j44, q9 j19, q17 j7, q20 j18, q22 j28, q22 j33, and q9 j32 with 375 M rows per partition: 9.081 vs 9.081 GiB); **1.10 to 1.29** on 16 joins whose build has STRING columns that never left the GPU (the F2 term; largest q19 j9 1.29, q7 j28 / j38 1.24, q9 j22 1.23); **below 1** only on 17 builds of 1 to 25 rows, where need is the minimum hash table (0.5 to 1 KiB in absolute terms).
- Round 2 for comparison: 3x was 0.60 x need on the 4 B/row builds and up to 1.74 x need on wide ones.

```
| q | join | type/table | verdict | parts | rows/part | recorded B/row | charge GiB | measured need GiB | charge / need | charge - need (bytes) | need / recorded bytes |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 2 | 7 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 2 | 15 | INNER/distinct | activated open | 1 | 5 | 25.6 | 0.000 | 0.000 | 0.42 | -360 | 4.81 |
| 2 | 28 | INNER/distinct | activated open | 4 | 1999643 | 176.5 | 0.657 | 0.583 | 1.13 | +79985760 | 1.77 |
| 2 | 25 | INNER/distinct | activated open | 4 | 799927 | 26.0 | 0.039 | 0.033 | 1.18 | +6399456 | 1.69 |
| 2 | 42 | - | closed build_layout_pending ev=0 | - | - | - | - | no reading or no BUILD_PROBE table | - | - | - |
| 3 | 8 | INNER/distinct | activated open | 4 | 30003569 | 4.0 | 0.559 | 0.559 | 1.00 | -496 | 5.00 |
| 3 | 15 | INNER/distinct | activated open | 4 | 147060214 | 15.0 | 4.246 | 4.246 | 1.00 | -416 | 2.07 |
| 5 | 35 | INNER/distinct | activated open | 4 | 10000000 | 8.0 | 0.224 | 0.224 | 1.00 | -512 | 3.00 |
| 5 | 10 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 5 | 18 | INNER/distinct | activated open | 1 | 5 | 25.6 | 0.000 | 0.000 | 0.42 | -360 | 4.81 |
| 5 | 25 | INNER/distinct | activated open | 4 | 29997971 | 24.0 | 1.341 | 1.118 | 1.20 | +239983776 | 1.67 |
| 5 | 32 | INNER/distinct | activated open | 4 | 45508350 | 28.0 | 2.373 | 2.034 | 1.17 | +364066856 | 1.71 |
| 7 | 9 | INNER/distinct | activated open | 1 | 2 | 25.0 | 0.000 | 0.000 | 0.18 | -450 | 11.00 |
| 7 | 38 | INNER/distinct | activated open | 4 | 2999334 | 21.0 | 0.117 | 0.095 | 1.24 | +23994680 | 1.62 |
| 7 | 21 | INNER/distinct | activated open | 1 | 2 | 25.0 | 0.000 | 0.000 | 0.18 | -450 | 11.00 |
| 7 | 28 | INNER/distinct | activated open | 4 | 800280 | 21.0 | 0.031 | 0.025 | 1.24 | +6402248 | 1.62 |
| 7 | 35 | INNER/hash | activated open | 4 | 36464027 | 35.0 | 2.377 | 2.105 | 1.13 | +291712272 | 1.77 |
| 8 | 6 | INNER/distinct | activated open | 1 | 25 | 19.4 | 0.000 | 0.000 | 0.77 | -283 | 2.58 |
| 8 | 47 | INNER/distinct | activated open | 4 | 2498013 | 19.1 | 0.089 | 0.072 | 1.23 | +17685280 | 1.63 |
| 8 | 44 | INNER/distinct | activated open | 4 | 1332415 | 4.0 | 0.025 | 0.025 | 1.00 | -272 | 5.00 |
| 8 | 19 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 8 | 27 | INNER/distinct | activated open | 1 | 5 | 8.0 | 0.000 | 0.000 | 0.22 | -432 | 13.80 |
| 8 | 34 | INNER/distinct | activated open | 4 | 30002171 | 12.0 | 0.782 | 0.782 | 1.00 | -336 | 2.33 |
| 8 | 41 | INNER/distinct | activated open | 4 | 91139462 | 22.0 | 3.735 | 3.735 | 1.00 | +0 | 2.00 |
| 9 | 32 | INNER/distinct | activated open | 4 | 375018132 | 10.0 | 9.081 | 9.081 | 1.00 | -448 | 2.60 |
| 9 | 9 | INNER/distinct | activated open | 1 | 25 | 19.4 | 0.000 | 0.000 | 0.77 | -283 | 2.58 |
| 9 | 22 | INNER/distinct | activated open | 4 | 10000000 | 19.1 | 0.355 | 0.289 | 1.23 | +70794460 | 1.63 |
| 9 | 19 | INNER/distinct | activated open | 4 | 10870459 | 4.0 | 0.202 | 0.202 | 1.00 | -336 | 5.00 |
| 9 | 29 | INNER/hash | activated open | 4 | 43481836 | 27.1 | 2.193 | 1.869 | 1.17 | +347854744 | 1.70 |
| 10 | 25 | INNER/distinct | activated open | 4 | 25 | 19.4 | 0.000 | 0.000 | 0.77 | -283 | 2.58 |
| 10 | 10 | INNER/distinct | activated open | 4 | 14335168 | 12.0 | 0.374 | 0.374 | 1.00 | -512 | 2.33 |
| 10 | 21 | INNER/distinct | activated open | 4 | 11131345 | 20.0 | 0.415 | 0.415 | 1.00 | +0 | 2.00 |
| 11 | 7 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 11 | 14 | INNER/distinct | activated open | 4 | 399948 | 12.0 | 0.010 | 0.010 | 1.00 | -320 | 2.33 |
| 11 | 28 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 11 | 35 | INNER/distinct | activated open | 4 | 399948 | 12.0 | 0.010 | 0.010 | 1.00 | -320 | 2.33 |
| 12 | 8 | INNER/hash | activated open | 4 | 31165956 | 22.0 | 1.277 | 1.045 | 1.22 | +249328344 | 1.64 |
| 14 | 6 | INNER/distinct | activated open | 4 | 49991711 | 32.6 | 3.036 | 2.663 | 1.14 | +399933712 | 1.75 |
| 15 | 13 | INNER/hash | activated open | 4 | 1 | 16.0 | 0.000 | 0.000 | 0.03 | -1008 | 65.00 |
| 15 | 19 | INNER/hash | activated open | 1 | 1 | 36.0 | 0.000 | 0.000 | 0.07 | -988 | 29.44 |
| 16 | 11 | INNER/distinct | activated open | 2 | 29700215 | 49.7 | 2.747 | 2.304 | 1.19 | +475203520 | 1.68 |
| 17 | 7 | INNER/distinct | activated open | 4 | 200585 | 4.0 | 0.004 | 0.004 | 1.00 | -368 | 5.00 |
| 17 | 21 | - | closed build_layout_pending ev=0 | - | - | - | - | no reading or no BUILD_PROBE table | - | - | - |
| 18 | 17 | INNER/distinct | activated open | 4 | 37502585 | 30.0 | 2.096 | 2.096 | 1.00 | +0 | 2.00 |
| 18 | 14 | SEMI/filtered | activated open | 4 | 63430 | 8.0 | 0.001 | 0.001 | 1.00 | -416 | 3.00 |
| 18 | 24 | INNER/distinct | activated open | 4 | 63430 | 44.0 | 0.005 | 0.005 | 1.10 | +507496 | 1.82 |
| 19 | 9 | INNER/distinct | activated open | 4 | 480774 | 35.8 | 0.032 | 0.025 | 1.29 | +7692432 | 1.55 |
| 20 | 7 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 20 | 18 | SEMI/filtered | activated open | 3 | 2174140 | 4.0 | 0.040 | 0.040 | 1.00 | -320 | 5.00 |
| 20 | 31 | SEMI/filtered | activated open | 4 | 347054 | 8.0 | 0.008 | 0.008 | 1.00 | -288 | 3.00 |
| 20 | 46 | - | closed build_layout_pending ev=0 | - | - | - | - | no reading or no BUILD_PROBE table | - | - | - |
| 21 | 7 | INNER/distinct | activated open | 1 | 1 | 4.0 | 0.000 | 0.000 | 0.04 | -496 | 129.00 |
| 21 | 21 | INNER/distinct | activated open | 4 | 399867 | 34.0 | 0.025 | 0.022 | 1.13 | +3198944 | 1.76 |
| 21 | 18 | INNER/distinct | activated open | 4 | 182706545 | 8.0 | 4.084 | 4.084 | 1.00 | -496 | 3.00 |
| 21 | 33 | SEMI/filtered | activated open | 4 | 69665236 | 8.0 | 1.557 | 1.557 | 1.00 | -448 | 3.00 |
| 21 | 42 | LEFT/hash | activated open | 4 | 17410790 | 32.0 | 1.038 | 1.038 | 1.00 | +0 | 2.00 |
| 22 | 28 | SEMI/filtered | activated open | 2 | 19092648 | 4.0 | 0.356 | 0.356 | 1.00 | -384 | 5.00 |
| 22 | 33 | ANTI/filtered | activated open | 4 | 47744004 | 4.0 | 0.889 | 0.889 | 1.00 | -448 | 5.00 |

totals: {'iterations': 22, 'failed': 0, 'activated open': 55, 'partitions': 170, 'partitions charge < need': 92, 'joins with a reading and a built table': 55, 'joins charge < need': 35, 'closed build_layout_pending evaluations=0': 3}
charge / need over joins: min 0.031 max 1.288
```

### 10.3 Gates on the final head cb764adc (all run in this round)

**a. Per-commit build + own tests** (`runs/s6r3/bin/walk.sh`, `$R/wt-s6-split`, targets `sirius_library sirius_unittest sirius_cuda_fault_test`, release; one lock hold per build and per test run; logs `runs/s6r3/logs/walk_<n>_*.log`). Spec grows with the series: 1 `[dynamic_filter][channel_lifecycle]`; 2 + `[dynamic_filter][publication_lifecycle]`; 3 + `[closure_wake]`; 4 + `[physical_partition]`; 5-10 + `[early_probe],[physical_concat]`. Commits 1-3 were walked under the tree-identical hashes of the fold before the commit messages were stripped of trailing blank lines (24cd3549 = c87d40b3, e91620f6 = 2c311135, cf921006 = f162e66c; same trees 23762f73, 7a1cb3fe, 46a4d748).

```
1 24cd3549 build=0 test=0 [All tests passed (400 assertions in 11 test cases)] 09:36:30 | feat(dynamic-filter): read channel and session terminal state without a lock
2 e91620f6 build=0 test=0 [All tests passed (570 assertions in 19 test cases)] 09:48:12 | test(dynamic-filter): guarantee a finalized construction site leaves its session terminal
3 cf921006 build=0 test=0 [All tests passed (610 assertions in 25 test cases)] 09:59:03 | feat(pipeline): request operators when a pipeline finishes
4 1110c507 build=0 test=0 [All tests passed (2927 assertions in 89 test cases)] 10:10:15 | feat(partition): record the bytes and rows a PARTITION's tasks routed
5 08e99acd build=0 test=0 [All tests passed (18344 assertions in 129 test cases)] 10:22:53 | feat(hash-join): decide Early Probe Activation and its Memory Admission
6 7e919a6d build=0 test=0 [All tests passed (18383 assertions in 131 test cases)] 10:34:03 | feat(hash-join): find a probe side's Started Consumers and latch one early activation
7 4a69fad7 build=0 test=0 [All tests passed (43549 assertions in 149 test cases)] 10:48:13 | feat(hash-join): activate the probe side early, off by default
8 a7d1a356 build=0 test=0 [All tests passed (43549 assertions in 149 test cases)] 10:59:56 | feat(hash-join): activate the probe side early for joins that publish dynamic filters
9 26c65c57 build=0 test=0 [All tests passed (43549 assertions in 149 test cases)] 11:09:08 | feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join
10 cb764adc build=0 test=0 [All tests passed (43549 assertions in 149 test cases)] 11:19:10 | docs(hash-join): document Early Probe Activation
```

**b. Full suite** (`flock $R/machine.lock pixi run make test` in `$R/wt-s6-split` at cb764adc, rc=0, log `runs/s6r3/logs/maketest.log`):

```
shard-0        exit 0      286s  All tests passed (2376108 assertions in 822 test cases)
shard-1        exit 0       65s  test cases:   822 |   821 passed | 1 failed as expected
shard-2        exit 0       87s  All tests passed (4351610 assertions in 822 test cases)
shard-3        exit 0      213s  All tests passed (36155991 assertions in 822 test cases)
shard-4        exit 0      142s  All tests passed (5024828 assertions in 821 test cases)
shard-5        exit 0       45s  All tests passed (126198 assertions in 821 test cases)
shard-6        exit 0      234s  All tests passed (1143214 assertions in 821 test cases)
shard-7        exit 0       68s  All tests passed (512855 assertions in 821 test cases)
context        exit 0       41s  All tests passed (51 assertions in 5 test cases)
cuda_fault     exit 0        2s  All tests passed (558 assertions in 8 test cases)
fault_mgpu     exit 0       25s  All tests passed (26151 assertions in 18 test cases)
multi_gpu      exit 0      145s  All tests passed (5731587 assertions in 170 test cases)
late_mat       exit 0       19s  All tests passed (818214 assertions in 167 test cases)
late_mat_fused exit 0        6s  All tests passed (117 assertions in 2 test cases)
```

**c. pre-commit** on the 42 files of `6a613171..prod/s6` (`runs/s6r3/logs/precommit.log`): every hook passes, except clang-format on `src/planner/sirius_plan_comparison_join.cpp`, whose two unformatted hunks (`:734`, `:901`) are the base's (#2570; round-1 item F4), not S6's one line.

**d. Sanitizers** (branch `san/s6-r3` = head + the 2 san-only commits, `$R/wt-review-s6-tsan`; spec `[early_probe],[closure_wake],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[physical_concat],[routing_record]`; logs `runs/s6r3/logs/{tsan,asan,lsan}_s6.log`): TSan, ASan and LSan (explicit leak check) each "All tests passed (41359 assertions in 94 test cases)". ASan 0 reports, LSan 0 reports. TSan 11 reports, none with a frame of this work: 10 inside DuckDB's bundled jemalloc (`tcache.c:382/401`, `base.c:545`), 1 in cuCascade `cuda_event_completion_poll.hpp` (`bump_ticket`), the two pre-existing families of rounds 1 and 2. The new race tests 3 more times under TSan: pass 3/3, reports 0 / 1 / 1 (jemalloc).

**e. Result identity** (`python3 runs/s6r3/bin/identity.py`, `runs/s6r3/out/identity.md`): **22 / 22** TPC-H SF1000 queries give one md5 (q11 sorted) over all 9 processes per query: base binary `prod/stack3-2570-on-xfer` 6a613171 (`$R/wt-stack3`), origin/main f1595eb3 (`$R/wt-main`), and the head in modes off, all_joins (SET) and default.

**f. Timing, same binary, all_joins vs off** (`$R/wt-s6` = head tree; `SET sirius_test_early_probe_activation` under `SIRIUS_ENABLE_TEST_OPTIONS=1`; config `/home/ubuntu/sirius/specific_config.yaml` unmodified, md5 30cb0741; fresh process per query, 9 iterations = 1 warm + 8 hot, first hot dropped, order per query allset, off, main, default, default, main, off, allset in one lock hold, n = 14 per arm, medians ms; 176 processes, all rc 0; `python3 runs/s6r3/bin/table.py off allset s1`):

| q | off | allset | delta | % | result |
|---|---|---|---|---|---|
| 1 | 465.7 | 466.3 | +0.6 | +0.1 | same |
| 2 | 154.2 | 130.7 | -23.5 | -15.2 | same |
| 3 | 621.2 | 577.8 | -43.5 | -7.0 | same |
| 4 | 308.3 | 308.3 | -0.0 | -0.0 | same |
| 5 | 687.6 | 628.8 | -58.8 | -8.5 | same |
| 6 | 377.6 | 377.8 | +0.2 | +0.0 | same |
| 7 | 704.2 | 684.6 | -19.6 | -2.8 | same |
| 8 | 895.2 | 849.1 | -46.1 | -5.2 | same |
| 9 | 1420.1 | 1313.4 | -106.6 | -7.5 | same |
| 10 | 878.1 | 871.3 | -6.7 | -0.8 | same |
| 11 | 174.9 | 176.5 | +1.7 | +0.9 | same |
| 12 | 687.4 | 681.4 | -6.0 | -0.9 | same |
| 13 | 1272.0 | 1270.2 | -1.8 | -0.1 | same |
| 14 | 686.8 | 643.1 | -43.7 | -6.4 | same |
| 15 | 531.5 | 530.9 | -0.7 | -0.1 | same |
| 16 | 305.0 | 281.2 | -23.7 | -7.8 | same |
| 17 | 497.0 | 497.1 | +0.1 | +0.0 | same |
| 18 | 1102.2 | 1016.2 | -86.0 | -7.8 | same |
| 19 | 868.5 | 868.0 | -0.5 | -0.1 | same |
| 20 | 770.3 | 768.1 | -2.2 | -0.3 | same |
| 21 | 1111.3 | 1055.1 | -56.3 | -5.1 | same |
| 22 | 381.9 | 366.1 | -15.8 | -4.1 | same |
| sum | 14901 | 14362 | -539 | -3.62 | |

**-539 ms (-3.62 %)**, no query worse (last full figure: -524 ms, -3.52 %). Activation from the INFO logs of the two all_joins processes per query (`python3 runs/s6r3/bin/g3.py s1_allset1 s1_allset2`, 18 hot windows per query set): **55 joins activated in every pass** (990 activations / 18 windows; 42 with a Publication Plan, 13 without), **0 refused, 0 held** (no join closed after waiting for its build), 3 per pass closed with `evaluations=0` (q2 j42, q17 j21, q20 j46: never waited for a build in BUILD_PROBE mode).

**h. Campaign headline: origin/main f1595eb3 vs the S6 head, default settings, no test options** (same session and protocol, ABBA; `python3 runs/s6r3/bin/table.py main all s1`):

| q | main | all | delta | % | result |
|---|---|---|---|---|---|
| 1 | 466.0 | 468.3 | +2.2 | +0.5 | same |
| 2 | 156.6 | 128.8 | -27.8 | -17.8 | same |
| 3 | 599.6 | 577.4 | -22.1 | -3.7 | same |
| 4 | 322.1 | 308.8 | -13.3 | -4.1 | same |
| 5 | 683.1 | 628.6 | -54.4 | -8.0 | same |
| 6 | 377.9 | 377.5 | -0.4 | -0.1 | same |
| 7 | 741.7 | 684.5 | -57.2 | -7.7 | same |
| 8 | 897.0 | 850.3 | -46.7 | -5.2 | same |
| 9 | 1416.4 | 1310.6 | -105.8 | -7.5 | same |
| 10 | 917.2 | 875.0 | -42.2 | -4.6 | same |
| 11 | 175.8 | 174.2 | -1.6 | -0.9 | same |
| 12 | 704.2 | 681.5 | -22.6 | -3.2 | same |
| 13 | 1274.4 | 1271.9 | -2.5 | -0.2 | same |
| 14 | 686.1 | 651.2 | -34.9 | -5.1 | same |
| 15 | 531.2 | 531.2 | -0.0 | -0.0 | same |
| 16 | 303.7 | 284.3 | -19.5 | -6.4 | same |
| 17 | 496.5 | 496.8 | +0.3 | +0.1 | same |
| 18 | 1101.8 | 1017.8 | -84.0 | -7.6 | same |
| 19 | 867.3 | 868.4 | +1.0 | +0.1 | same |
| 20 | 766.1 | 767.9 | +1.8 | +0.2 | same |
| 21 | 1428.5 | 1057.9 | -370.6 | -25.9 | same |
| 22 | 395.5 | 366.7 | -28.8 | -7.3 | same |
| sum | 15309 | 14380 | -929 | -6.07 | |

**15309 -> 14380 ms: -929 ms (-6.07 %)**, results identical 22/22, no query worse (largest: q21 -370.6, q9 -105.8, q18 -84.0, q7 -57.2, q5 -54.4). This is the whole stack (transfer PRs, #2569, #2570, S6) against main.

**g. Pressure** (TEST configs `runs/s6r/pressure/test_config_<12g|16g|20g>.yaml` only; q3, q9, q18; 5 iterations; all_joins and off back to back; `python3 runs/s6r3/bin/ptable.py p_ 12g,16g,20g 3,9,18`, `runs/s6r3/out/pressure.md`): 18 processes, all rc 0, none hung. Results all_joins == off in all 9 (config, query) pairs. The demand of a join on a given GPU is identical in 5/5 iterations everywhere (the printed third decimal differs only when a different GPU decides: hash partitions are not equal). Verdicts: 12g and 16g: every join that waited for its build is activated (q3 j8 0.559, j15 4.246 GiB, which the 3x rule refused at 12g with 6.163 against 5.842 of room; q9 j19 0.202, j22 0.355, j29 2.193; 16g q18 j14 0.001, j17 2.096, j24 0.005); q9 j32 is closed `build_layout_pending evaluations=0` at 12g/16g (not BUILD_PROBE there). 20g: q9 j32 refused in 5/5 at 9.080 against 6.323 GiB of room (its measured need is 9.081: a correct refusal). 12g q18: the GPU query fails in 5/5 iterations in BOTH arms (PARTITION runs out of memory for good, as in round 2), no `[early_probe]` line, the CPU answers, results equal.

### 10.4 Docs changed in this round

`memory-management.md` (formula `need(p) = bytes + max(bytes, rows x 16)`, its three steps, what the cost model leaves out, bytes = landed size, "never too lenient" removed), `operators.md` (routing record: rows and landed bytes), `task-creator.md` (a join left armed by a failed query logs no line), GLOSSARY (Build-Progress Demand is computed from routed bytes and rows), `early_probe_activation.hpp`, `sirius_physical_partition.hpp`, `data_batch_utils.hpp`. `memory-management.md` words the rounding as "measured: up to 1 KiB on a table of a few rows"; the validation above shows the same sub-KiB rounding on large tables too (a sharper sentence was not folded in, to keep the gated head).

### 10.5 Open for a human decision

1. **Restored key columns.** When a build key arrives in a compressed carrier, `prepare_join_keys` restores it to the hash key type and the slot keeps that column beside the hash table (up to `size_of(key type)` per row and key). Neither BUILD_PROBE selection nor this charge counts it. It occurred on none of the 55 benchmark joins. Options: (a) leave as documented (done); (b) add `rows x sum of key widths` to the charge always (sound, +20 to 33 % on builds that restore nothing); (c) add the term to the engine's BUILD_PROBE cost model and let the charge follow. Proposal: (c), outside S6.
2. **Capacity rounding (< 1 KiB per hash table).** Strict "charge >= need" needs an allowance of 1 KiB per partition; no such number exists in the engine. Proposal: leave.
3. **cuCascade widens STRING offsets to 64 bits on every return from host or disk** (+4 B per row and STRING column, +27 % on q9 join 22). S6 now counts it; whether the widening itself is wanted is a cuCascade question.
4. Unchanged from round 2: Memory Admission bounds the build only and reserves nothing (round-1 F5).

### 10.6 State left behind

Nothing of this round is running. `$R/wt-s6`: clean at cb764adc, full build of that tree. `$R/wt-review-s6-r2`: sources restored to `review/s6-r2` + the reviewer's uncommitted lines, but its build directory now holds the instrumented round-3 head. Temporary branches: `wip/s6-r3-split`, `wip/s6-r3-folded`, `wip/s6-r3-tested-tree`, `san/s6-r3`. No push, no PR. PR text drafts: `notes/pr_descriptions/s6.md`, `notes/pr_descriptions/2570_contract_addendum.md`.

## Checkpoint log (chronological; newest last)

- 2026-11-28 17:20 start. Required reading done (design in full, issues, prototype notes 6-8, recipe). Worktree
  `$R/wt-s6` created on new branch `prod/s6-contract-2570` from 67aeb069; submodule init running. No code yet.
- 17:30 C2 + C1 committed on `prod/s6-contract-2570` (96cae353 C2, 9f411000 C1); `[dynamic_filter][channel_lifecycle]`,
  `[dynamic_filter][publication_lifecycle]` green (16 cases). `prod/s6` branched from it. Build needs pixi 0.85:
  scripts `$R/runs/s6/bin/build.sh` (build wt-s6 under the lock) and `ut.sh '<catch spec>'`.
- Naming decision: `src/op/dynamic_filter/GLOSSARY.md` is binding and already has "Early Probe Activation",
  "Build Layout Completion", "Ordinary Probe Activation", "Memory Admission", "Consumer"; "layout stable" is an Avoid
  word. Code therefore says `early_probe_activation` / `activation_verdict::build_layout_pending` etc. Design term
  "Early Probe Release" = glossary "Early Probe Activation"; "Started Scans" = "Started Consumers" (scan Consumers AND
  DYNAMIC_FILTER-operator Consumers of the started pipelines: over-approximation, design 5.3 rule).
- ~18:00 S6 code written, first build running (uncommitted in wt-s6, branch prod/s6): Closure Wake
  (`sirius_physical_operator::request_on_pipeline_close`, `sirius_pipeline::post_closure_wakes`), module
  `src/op/early_probe_activation.{hpp,cpp}` + `early_probe_mode.hpp`, join hint change, `wire_early_probe_activation`
  called in `sirius_engine::initialize_internal` after `materialize_repository_wiring`, internal setting
  `sirius_test_early_probe_activation` (off|filter_joins|all_joins) -> `operator_params::early_probe`, 2 stats counters,
  tests `test/cpp/operator/test_early_probe_activation.cpp`, `test/cpp/pipeline/test_pipeline_closure_wake.cpp`.
  Next: get it compiling + green, split into the plan's commits, then gates.
- 18:05 engine works: q3 smoke, both joins `activated verdict=open evaluations=1`, demand 0.3 / 5.7 GiB, headroom 51.1 GiB.
  Unit: `[early_probe],[closure_wake]` 18 cases green. Fixes on the way: (1) operators learn their pipeline only in
  `planner::query` construction, so `wire_early_probe_activation` is called in `sirius_engine` between `create_query`
  and `start_query` (not in `initialize_internal`); (2) `memory_space::get_max_memory()` is the reservation limit, not
  the capacity: usage = configured capacity - available (capacity + stop threshold both from the Sirius config).
  Everything is in ONE wip commit on `prod/s6` (to be split into the per-step commits at the end; final tree must stay
  byte-identical to the measured build). Default mode already `all_joins` (final). Run scripts: `$R/runs/s6/bin/`
  (`one_query.sh <label> <arm> <q> <iters>`, arms base|all|filter|off|allset; `session.sh`; `table.py`; `g3.py`;
  `shapes.sh` / `shapes.py` / `shapes_cmp.py`). Test config for pressure: `$R/runs/s6/pressure/test_config_20g.yaml`.
  Next: gate session (4 arms, palindromic order, per query one lock hold), then G5 trace pass, G7, G8, pressure, full
  unit suite, history split.
- 18:06 measured build = wip commit 16032c29 on `prod/s6`, tree ce0c7771 (wt-s6, default all_joins). Gate session started:
  `session.sh g1 6 base,all,filter,off,off,filter,all,base <q...>` (per query one lock hold, 8 fresh processes, 1 warm +
  5 hot each; table.py drops the first hot). Chunks q1-5 (running), then 6-10, 11-15, 16-19, 20-22. Tables:
  `python3 $R/runs/s6/bin/table.py base all g1` (also `base filter g1`, `base off g1`), `g3.py $R/runs/s6/g1_all1 ...`,
  memory `python3 $R/runs/veager/bin/mem.py $R/telemetry/s6_g1_ base1 all1`.
- History split in progress in a SECOND worktree `$R/wt-s6-split` (branch `split/s6`, from 9f411000) so wt-s6 keeps the
  measured binary: c3 Closure Wake committed there (33675a0d, verification build queued: `split_step.sh '<spec>'` ->
  `$R/runs/s6/split.status`). Planned series: c3 closure wake; c4 pure policy (+ mode header, pure tests); c5 walk +
  latch + join's recorded build inputs + stats; c6 join hint + wire pass + engine + mode plumbing default off (plan
  steps 6-8 in one commit: bind happens in one post-planning pass, admission lives in the latch); c9 default
  filter_joins; c10 default all_joins; c11 docs + GLOSSARY. Final tree must equal the measured tree except comments.
  When done: `git branch -f prod/s6 split/s6` (after verifying `git diff 16032c29 split/s6` is comments/docs only).
- TODO list: G5 trace pass (`SIRIUS_LOG_LEVEL=trace session.sh lp 2 base,all 1..22`; `runs/veager/bin/cmp_logs.py
  $R/runs/s6/lp_base1 $R/runs/s6/lp_all1`; Quent: parse_df.py + quent_df.py + qdf_sum.py), G8 shapes
  (`flock .. shapes.sh base|all|filter|off|cpu [pinned]`, `shapes_cmp.py base all filter off`), shadow rule check
  (q21 j18 / q8 j41 `reason=shadowed` in DEBUG logs), pressure (`CFG=$R/runs/s6/pressure/test_config_20g.yaml`),
  full unit suite (`pixi run make test` under lock) + `[multi_gpu]`, pre-commit -a, final rebuild of final tree.
- 20:25 TIMING SESSION DONE (tag g1; 22 queries x 4 arms x 2 processes x 6 iterations, 176 processes rc=0, one lock hold per
  query, order base,all,filter,off,off,filter,all,base). Tables `$R/runs/s6/out/{g1_all,g2_filter,g4_off,g3_all,g3_filter,
  g3_off,g7_mem}.md`. G1 all_joins vs base: 14881 -> 14335 = **-546 ms (-3.67%)**, no query worse, 22/22 results same
  -> PASS, hint route kept, variant B NOT needed. G2 filter_joins: -267 ms. G4 off: +3 ms. G3: 55 distinct joins
  activated in every hot window (660 activations / 12 windows), 0 held, 3 per pass closed with evaluations=0
  (MIXED_JOIN / never BUILD_PROBE), max demand 9.7 GiB, min headroom 40.7 GiB. G7 q18 resident batches worst GPU
  15.7 -> 18.5 / 19.6 GiB (+2.8 / +3.9; bound 3.5: marginal in 1 of 2 processes), 0 OOM lines.
- History split DONE and verified in `$R/wt-s6-split` (branch `split/s6`, head b25915b4; per-commit build + focused
  tests in `$R/runs/s6/split.status`): 33675a0d closure wake, 7dc9844e policy, ed0fcef8 walk + latch, 31ce1984 join
  + wiring (default off), adb67540 default filter_joins, f8784aea default all_joins, b25915b4 docs. Its tree = the
  measured tree + comment-only header change + removal of one unused test constant. STILL TO DO: point `prod/s6` at
  it, final full build + full unit suite there, pre-commit -a.
- Running: trace pass (tag lp), shapes (base/all/filter/off done or running; cpu + pinned pending), pressure pr20 / pr10.
- 22:05 ALL GATES DONE, notes sections 0-5 written. `prod/s6` moved (soft reset in wt-s6, tree unchanged) to the verified
  split series: head b25915b4; `prod/s6-contract-2570` 9f411000. Full unit suite green on b25915b4 (`$R/logs/s6_make_test.log`).
  Trace pass (tag lp), shapes (base, all, filter, off, cpu, base_pinned, all_pinned), pressure (pr20, pr16, pr12, pr11, pr10)
  all finished; tables in `$R/runs/s6/out/`. `$R/wt-s6` rebuilt at b25915b4 (22:03). Nothing of this agent is left running
  except a one-process sanity run of the final build (label `final_all1`, q9).
  Housekeeping: a stray fork branch `dfperf/prod/s6-split-verified` (same commit as `dfperf/prod/s6`) was pushed by an
  earlier backup; local branch `split/s6` (wt-s6-split) = prod/s6. Both can be deleted.
  NEXT (orchestrator): reviewer agent on `prod/s6-contract-2570..prod/s6` and on the two contract commits; move C1 / C2
  into #2570; decide on open items 2, 3, 5 of section 5.
- 22:10 final build sanity (one process, q9, wt-s6 at b25915b4): hot 1302 / 1303 / 1283 ms (measured all-arm median 1302), 20 activation lines, result = base. Nothing left running.
- 2026-11-29 review-resolution agent start: reading done (review, impl notes). Next: backup branches, rebase onto 3de4ff90.
- rebased cleanly onto 3de4ff90 (no conflicts): prod/s6 = 8f181491 (interim), old heads kept as prod/s6-pre-review b25915b4, prod/s6-contract-2570-pre-review 9f411000. Decision F1: stable demand (CONCAT records claimed bytes per partition) + refusal final. Subagent started for engine refusal test + F5 proposal (outputs: notes/s6_engine_refusal_test.patch, notes/s6_F5_proposal.md). Editing wt-s6 (uncommitted).
- WIP commit on prod/s6 d5b8c529 holds F1 (CONCAT claimed bytes + refusal final), F3 header text, F4 churn removed, P3 input order + memory_admission_spaces helper; build running (runs/s6v/logs/build_wip1.log). To fold into the series later.
- WIP commits on prod/s6 (d5b8c529 code, cecd4765 docs, c1f499fb format). Fold tool: runs/s6v/bin/fold.py + runs/s6v/fold.json + msg/ (dry run ok: tmp/s6-fold-test). Draft of notes section: notes/s6_resolution_draft.md. Subagent wip/s6-tests (wt-s6-tests) adopting reviewer tests as 4 fixup commits. Gate scripts: runs/s6v/bin (base arm = wt-stack2).
- 00:53 WIP c1f499fb builds (3 targets) and '[early_probe],[closure_wake],[physical_concat],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle]' pass: 16289 assertions / 72 cases. Waiting: subagent wip/s6-tests (reviewer tests), subagent engine test + F5 proposal. Then: cherry-pick test commits, fold (fold.py), per-commit build walk, full make + make test, sanitizers, pre-commit, identity + timing.
- 00:56:00 FOLDED: prod/s6 = a771319a (9 commits on 3de4ff90), prod/s6-contract-2570 = 26784ecf; pre-fold tree kept as wip/s6-final-tree. Reviewer tests adopted (subagent, 10 cases: 3 in C2, 2 in c3, 5 in c6 races file + shared fixture header). post_closure_wakes now catches non-std exceptions. pre-commit on S6 files passes. Next: full make in wt-s6 (log runs/s6v/logs/make_final.log), then walk.sh prod/s6 (runs/s6v/walk.status; resume with walk.sh prod/s6 <n>).
- 01:18:15 timing session t1 (allset,off,off,allset,base; 9 iters) q1-4 done; continuing q5.. in chunks: (cd runs/s6v && bin/session.sh t1 9 allset,off,off,allset,base <q...>); table: python3 bin/table.py off allset t1 ; identity: table.py base allset t1. walk: see runs/s6v/walk.status. san: runs/s6v/san.status
- 01:19:42 SANITIZERS on final head a771319a (+2 san-only commits, branch san/s6, wt-review-s6-tsan): TSan, ASan, LSan(explicit leak check) each 'All tests passed (40532 assertions in 82 test cases)', 0 reports; spec [early_probe],[closure_wake],[dynamic_filter][channel_lifecycle],[dynamic_filter][publication_lifecycle],[physical_concat]; logs runs/s6v/logs/{tsan,asan,lsan}_s6.log
- 01:23:36 REFOLD after subagent report: unreadable batch (writer-held) no longer closes the latch (reading repeated); engine refusal test added (test_early_probe_memory_refusal.cpp, c6). prod/s6 = d3ae8829, prod/s6-contract-2570 = 736ac09c. Commits 1-4 trees unchanged vs previous fold (walk results 1,2 carried: new hashes e778f4ca, 736ac09c). Timing t1 q1-4 of previous head discarded (runs/s6v/t1_discarded); restart as tag t2 after full make. Walk restarts at 3. Sanitizers to rerun.
- 02:37:46 walk on d3ae8829 series: commits 1-4, 6-9 build + pass (runs/s6v/walk.status); commit 5 failed to build (test file kept old fixture names). Refolded with a hand-merged c5 test file (runs/s6v/ovr/c5_test.cpp, fold.json 'override'): tmp/s6-folded = d1f300b7, trees of all commits except 5 identical to the walked ones (commit hashes differ only by committer date). Building/testing new commit 5 (5e5c15e9) now; then move prod/s6 -> d1f300b7, prod/s6-contract-2570 -> 1090d58e. Timing t2 running on wt-s6 binary = tree fc4e563a = final tree.
- 02:55:25 ALL 9 commits build (3 targets) + pass own tests. HEADS: prod/s6 = d1f300b7, prod/s6-contract-2570 = 1090d58e. Next: make test (wt-s6-split, log logs/s6v_make_test.log), sanitizer rerun (san/s6), timing chunk q14-22 running.
- 03:13:12 make test on d1f300b7: 7 shards ok, shard 5 one failure: adopted race test 'a reader that sees a session terminal sees its channel terminal' counted a stale read of writers_started (test flaw under load, not product). Fixed in the test (C2 commit), refolded: prod/s6 = 61ba7deb, contract = c110a38d. src/ identical to d1f300b7 (timed binary unaffected). Redo: walk 1-9, make test, sanitizers.
- 03:49:49 san on d1f300b7: ASan/LSan 0 reports, TSan 12 reports (84 cases, all pass), none with an S6 frame (DuckDB jemalloc + 1 cucascade::exec completion_slot), all from the engine-level test processes. Rerun on final head 61ba7deb pending (branch san/s6 rebased).
- 04:15:51 TIMING t2 DONE (22 q, order allset,off,off,allset,base, 9 iters, 110 processes rc 0, config md5 30cb0741): all_joins vs off -524 ms (-3.52%), none worse; all vs base -536; off vs base -12; results 22/22 same in all arms; 55 joins activated, 0 held. Tables runs/s6v/out/t2_*.md. Binary = wt-s6 built at tree of d1f300b7 (src identical to final 61ba7deb). Remaining: walk 4-9 on final series, make test, san rerun, notes.
- 04:43:27 san FINAL (61ba7deb): ASan/LSan 0 reports; TSan 14 reports all in jemalloc/cucascade poll from the engine test (84 cases pass). walk 1-7 ok; 8, 9, make test running. Then: python3 runs/s6v/bin/notes.py -> notes/s6_resolution_final.md -> append to IMPL_S6_PR.md.
- 04:53:08 RESOLUTION COMPLETE. Final heads prod/s6 61ba7deb, prod/s6-contract-2570 c110a38d. All gates in (section 6.3). Nothing left running by this agent.
- R2 (round 2, memory reading) start: old heads to keep = prod/s6 61ba7deb, prod/s6-contract-2570 c110a38d. Scripts/logs `$R/runs/s6m/`. Step 1: wt-s6 carries an UNCOMMITTED debug patch (`[early_probe_dbg]` lines in early_probe_activation.cpp + sirius_physical_partition.{hpp,cpp}); build log `runs/s6m/logs/build_dbg1.log`. Plan: reproduce findings 1+2 with it, then replace the batch-lock reading by a deposit-time ledger of routed build bytes on the build PARTITION.
- R2 takeover (new agent, from notes/R2_HANDOFF.md): design check by reading: PARTITION is always its own single-operator pipeline (build_pipelines), one claim (task_creator -> get_next_task_input_data, null when no batch) = one task = one sink (execute never returns null; OOM retries reuse the input, no re-claim), so claims == sinks on a healthy query. Draft fixes: designator order in bind_early_probe; a null batch pointer now saturates too (was 0); measurement doc form. Tests written (test_early_probe_activation.cpp memory + log-line cases, test_physical_partition.cpp `[routing_record]`), docs edited (memory-management, task-creator, GLOSSARY, operators). Build log runs/s6m/logs/r2_build2.log. Scratch: tmp/r2/.
- R2 step 1+2: wt-s6 working tree builds (3 targets, runs/s6m/logs/r2_build4.log rc=0) and the S6 selection + [physical_partition] passes: 43015 assertions / 144 cases (runs/s6m/logs/r2_tests2.log; runner runs/s6m/bin/s6tests.sh). Found while testing: cuCascade refuses a batch without data (data_batch::make/set_data throw) and a repository refuses a null batch, so an 'unsized routed batch' cannot be deposited at all; the record saturates its destination before the push throws and the input stays unrouted (pinned in [routing_record]).
- 05:31:07 R2 step 3+4: docs done; FOLDED (runs/s6m/bin/fold.py = s6v fold.py + keep-unchanged-commits, cfg runs/s6m/fold.json, messages runs/s6m/msg, overrides runs/s6m/ovr): prod/s6 = f8be56a3 (9 commits on 3de4ff90; C2/C1/c3 kept byte-identical, c4-c9 rewritten), prod/s6-contract-2570 = c110a38d unchanged. Tested tree kept as wip/s6-r2-tested-tree (tree 2e356036), git diff to new head empty; CONCAT files no diff vs 3de4ff90. c4/c5/c6 touched TUs pass -fsyntax-only (runs/s6m/logs/r2_syntax_*.log); per-commit build walk NOT done (step 6).
- 05:46:24 R2 step 5 in progress: debug pass (temp patch runs/s6m/out/debug_patch_r2_stability.diff applied UNCOMMITTED in wt-s6, full build r2_fullbuild_dbg2 rc=0) running as 'pgroup.sh r2e_ 5 12g,16g,20g 3,9,18' (waits on the machine lock behind other sessions). First 12g pass (r2d_): q3 j15 demand 6.163 in 5/5 (was 5.897..11.872), q9 all joins same demand in 5/5, 12g q18 fails 5/5 and logs NO [early_probe] line (not activated). Then: git checkout src/op/early_probe_activation.cpp, full build, final pass prefix r2_, table: python3 runs/s6m/bin/stab_table.py r2_ 12g,16g,20g 3,9,18 > runs/s6m/out/stability.md. Notes section draft: tmp/r2/notes_section.md (insert before the checkpoint log).
- 06:40:10 R2 step 5: debug pass done (r2e_, 9 runs rc=0), table runs/s6m/out/stability.md. Demand per (join, GPU) identical in all iterations and configs; printed demand of q18 j17 / 20g q9 j32 differs in the 4th digit only because a different GPU decides (hash partitions are not equal). 12g q18: 5/5 failed, join 17 held at build_layout_pending (claimed=1 routed=0), no [early_probe] line, not activated. Patch reverted; next: clean full build + confirmation runs prefix r2_ (12g q3, 12g q18).
- 06:54:05 R2 steps 1-5 + notes draft DONE (section 9 inserted before this log). prod/s6 = f8be56a3, prod/s6-contract-2570 = c110a38d. wt-s6: clean tree at f8be56a3, full build r2_fullbuild_clean rc=0 (binary = head, debug patch reverted). Clean confirmation r2_ (12g q3, q18) matches the debug pass. Remaining: step 6 gates (other agent), then fill section 9.8. Nothing of this agent left running.
- R3 (round 3) start 09:01:29: old heads kept as prod/s6-round2 f8be56a3, prod/s6-contract-2570-round2 c110a38d. prod/s6 rebased cleanly (9 commits, no conflict) onto prod/stack3-2570-on-xfer 6a613171 -> interim c4f2ccc4 (wt-s6). Scripts/logs $R/runs/s6r3/{bin,logs,out}. F2 cause MEASURED (runs/s6r2/r3f2_15g, temp patch runs/s6r3/bin/apply_f2dbg.py in wt-review-s6-r2): cuCascade host->GPU conversion widens STRING offsets INT32->INT64 (representation_converter_builtins.cpp reconstruct_column), +4 B x (rows+1) per STRING column, exact on q9 j22/j29. Fixes UNCOMMITTED in wt-s6 (F1 build_partition_demand = bytes + max(bytes, rows*16); record carries rows; bytes = landed_size_in_bytes; T1 tests; docs); build wip1 running.
- 09:17:44 R3: wip build rc=0, S6 selection + [physical_partition] 43549 assertions / 149 cases pass (runs/s6r3/logs/wip1_tests.log). Tested tree = wip/s6-r3-tested-tree. Record split (runs/s6r3/bin/split_record.sh -> wip/s6-r3-split) + fold (runs/s6r3/bin/fold.py, fold.json, msg/, ovr/) -> prod/s6 = cb764adc (10 commits on 6a613171; messages stripped of trailing blank lines, trees identical to the interim 0fc271ef series), prod/s6-contract-2570 = 2c311135 (PROVISIONAL until the per-commit walk passes). wt-s6 = full build of that tree. Next: walk (runs/s6r3/bin/walk.sh prod/s6 <first> <last>, status runs/s6r3/walk.status), then gates.
- 09:38:50 R3 gate c: pre-commit on the 42 files of 6a613171..prod/s6 (runs/s6r3/logs/precommit.log): every hook passes except clang-format on src/planner/sirius_plan_comparison_join.cpp, whose two unformatted hunks (:734, :901) are the base's (#2570), not S6's (S6 adds one line there); file restored. Walk 1 ok (400/11).
- 09:55:31 R3 gate d: san/s6-r3 (head tree + 2 san-only commits, wt-review-s6-tsan): TSan 94 cases pass, 11 reports (10 DuckDB jemalloc tcache/base, 1 cucascade bump_ticket; 0 with an S6 frame); ASan + LSan: see runs/s6r3/status.txt, logs runs/s6r3/logs/{tsan,asan,lsan}_s6.log. Walk 1-2 ok. Timing s1 q1-4 done (table.py off allset s1 / main all s1).
- 10:27:13 R3: walk 1-5 ok (runs/s6r3/walk.status); timing s1 q1-10 done, q11-16 running (bin/session.sh s1 9 allset,off,main,all,all,main,off,allset <q..>); identity base: bin/session.sh id 2 base <q..> (q1-11 running); validation pass v22 (instrumented head in wt-review-s6-r2, bin/v22.sh v22 <q..>) q1-11 running; v15g done. Remaining: walk 7-10, s1 q17-22, id q12-22, v22 q12-22, make test (bin/maketest.sh $R/wt-s6-split), pressure (bin/pgroup.sh p_ 5 12g,16g,20g 3,9,18), docs-only refold (memory-management.md wording uncommitted in wt-s6).
- 11:33:10 R3 gates a+b done: walk 10/10 build=0 test=0 (runs/s6r3/walk.status), make test rc in runs/s6r3/status.txt (log logs/maketest.log, wt-s6-split at head tree). Running: s1 q17-22, id q12-22, v22 q12-22. Then pressure + docs refold + notes.
- R3 COMPLETE: final heads prod/s6 cb764adc, prod/s6-contract-2570 2c311135 on 6a613171. All gates a-h in (section 10.3). f: -539 ms (-3.62 %); h: main 15309 -> 14380 ms (-929, -6.07 %); identity 22/22; 55 activated / 0 refused / 0 held per pass. Nothing left running.
- 21:13 make test at prod/s6 16d7c50c (wt-s6): rc=0, 14 steps exit 0 (runs/s6r4/logs/maketest_s6head.log). Timing main vs S6 head started: runs/s6r4/bin/session.sh s1 9 main,all,all,main <q...> (chunks), table 'python3 runs/s6r4/bin/table.py main all s1'.

## 11. Round 4 rebase (2026-11-29 evening; onto the stack over the round-3 transfer PR)

### 11.1 Heads and base

| Branch | Round 3 (kept as `<branch>-round3`) | Round 4 |
|---|---|---|
| `prod/s6-contract-2570` | 2c311135 | **c5ce3262** (same two commits) |
| `prod/s6` | cb764adc (10 commits on 6a613171) | **16d7c50c** (10 commits on 3aec80e0) |

Base: `prod/stack4-2570-on-xfer` **3aec80e0** (see IMPL_TRANSFER_PR.md "Round 3 / stack4 per-commit builds"). `$R/wt-s6` is reset to the new `prod/s6` (not built); `$R/wt-s6-split` is at 16d7c50c, built.

### 11.2 How rebased, conflicts, adaptations

`$R/notes/xfer_rebase/stack4/rebase_s6.sh --move-refs`: one `git cherry-pick` per commit of 6a613171..`prod/s6-round3` onto 3aec80e0 in `wt-s6-split`, with the original author, committer and both dates. No conflict, no adaptation: S6 uses none of the names that changed (`bloom_crossed_host`, `bloom_degraded`, `helper_cpus`, the publisher's `host_staged`; grep of cb764adc outside the two stack files: none). Checks: messages, identities and dates byte-identical to round 3, no trailer; each commit's diff has the same `git patch-id --stable` as its round-3 counterpart; `git diff cb764adc 16d7c50c` has the same patch-id as `git diff 6a613171 3aec80e0`; every C++ file S6 changes is clang-format clean at each of the 10 commits (the two hunks of `sirius_plan_comparison_join.cpp` that round 3 reported at :734 / :901 are repaired in the stack commits that introduced them).

### 11.3 Per-commit builds

`runs/s6r4/bin/walk.sh` (resumable; `wt-s6-split`, release, targets `sirius_library sirius_unittest sirius_cuda_fault_test`, one lock hold per build; results `runs/s6r4/logs/walk.txt`, logs `walk_<n>_build.log`). All diffs are identical to round 3, so every commit was built only; the round-3 full spec ran once at the head.

| # | commit (round 3) | subject | build | diff vs round 3; tests |
|---|---|---|---|---|
| 1 | f4a9e78e (c87d40b3) | feat(dynamic-filter): read channel and session terminal state without a lock | rc=0 | identical; build only |
| 2 | c5ce3262 (2c311135) | test(dynamic-filter): guarantee a finalized construction site leaves its session terminal | rc=0 | identical; build only |
| 3 | e579341e (f162e66c) | feat(pipeline): request operators when a pipeline finishes | rc=0 | identical; build only |
| 4 | 489ebfd5 (1110c507) | feat(partition): record the bytes and rows a PARTITION's tasks routed | rc=0 | identical; build only |
| 5 | b960959f (08e99acd) | feat(hash-join): decide Early Probe Activation and its Memory Admission | rc=0 | identical; build only |
| 6 | 266e4471 (7e919a6d) | feat(hash-join): find a probe side's Started Consumers and latch one early activation | rc=0 | identical; build only |
| 7 | f806a94a (4a69fad7) | feat(hash-join): activate the probe side early, off by default | rc=0 | identical; build only |
| 8 | cd913db8 (a7d1a356) | feat(hash-join): activate the probe side early for joins that publish dynamic filters | rc=0 | identical; build only |
| 9 | 26897c37 (26c65c57) | feat(hash-join): activate the probe side early for every eligible BUILD_PROBE join | rc=0 | identical; build only |
| 10 | 16d7c50c (cb764adc) | docs(hash-join): document Early Probe Activation | rc=0 | identical; full spec of round 3: 149 cases / 43549 assertions pass (same counts as round 3) |

pre-commit (`runs/xfer_rr/bin/pc.sh <worktree> run --from-ref prod/stack4-2570-on-xfer --to-ref HEAD`): contract head c5ce3262 rc=0 (13 hooks passed, 9 skipped, none failed; `runs/s6r4/logs/precommit_contract.log`); S6 head 16d7c50c rc=0 (15 passed, 7 skipped, none failed; `precommit_s6.log`); no file modified.

PR drafts: `pr_descriptions/2569.md` and `2570.md` name `constructed_filters::bloom` (`std::optional<bloom_transfer>`) instead of `bloom_crossed_host`; `s6.md` and `2570_contract_addendum.md` mention neither and are unchanged.

Not run by this rebase: full `make test`, identity, timing, sanitizers.

### 11.4 Gates


### 11.x Gates on the round-4 heads (caller; 2026-11-29 night)
- Heads: `prod/s6-contract-2570` **c5ce3262** (2 commits on `prod/stack4-2570-on-xfer` 3aec80e0), `prod/s6` **16d7c50c** (10 commits on 3aec80e0). Round-3 heads kept as `prod/s6-contract-2570-round3` 2c311135, `prod/s6-round3` cb764adc.
- Per commit: 10 x build rc=0, diffs identical to round 3 (build only), round-3 spec at the head 149 cases pass (`runs/s6r4/logs/walk.txt`).
- Full `pixi run make test`: contract head c5ce3262 (wt-s6-split) rc=0; S6 head 16d7c50c (wt-s6) rc=0; all 14 steps exit 0 in both (`runs/s6r4/logs/maketest_{contract,s6head}.log`, `maketest.txt`).
- pre-commit: clean at the contract head and at the S6 head from the 2570 head (subagent) and over `prod/xfer-main..prod/s6` (caller).
- Identity: 22 / 22 queries, one result md5 per query over the 4 processes (2 x main f1595eb3, 2 x S6 head, default settings); 88 processes rc=0.
- Timing main f1595eb3 vs S6 head 16d7c50c, default settings, unmodified `/home/ubuntu/sirius/specific_config.yaml` (md5 30cb0741), fresh process per query, 9 iterations (1 warm + 8 hot, first hot dropped), order main, all, all, main in one lock hold per query, n = 14 per arm, medians ms (`python3 runs/s6r4/bin/table.py main all s1`, `runs/s6r4/logs/table_main_all.md`): **15317 -> 14363 ms, -954 ms (-6.23 %)** (round 3: 15309 -> 14380, -929). No query worse.
- Not measured again: the same-binary all_joins vs off table (-539 ms, section 10.3 f) and the pressure runs; the S6 commits' diffs are byte-identical to round 3.

| q | n main/all | main | all | delta | % | process medians main / all | spread main / all | result | gate |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 14/14 | 466.7 | 465.8 | -1.0 | -0.2 | 467 466 / 467 464 | 13 / 16 | same | ok |
| 2 | 14/14 | 157.4 | 130.0 | -27.5 | -17.5 | 157 157 / 130 130 | 2 / 2 | same | ok |
| 3 | 14/14 | 595.5 | 576.2 | -19.3 | -3.2 | 595 596 / 576 576 | 60 / 19 | same | ok |
| 4 | 14/14 | 322.4 | 307.5 | -14.9 | -4.6 | 322 322 / 307 308 | 4 / 6 | same | ok |
| 5 | 14/14 | 682.0 | 629.1 | -53.0 | -7.8 | 682 683 / 629 628 | 35 / 31 | same | ok |
| 6 | 14/14 | 377.3 | 377.6 | +0.3 | +0.1 | 377 377 / 377 378 | 2 / 2 | same | ok |
| 7 | 14/14 | 742.5 | 683.1 | -59.3 | -8.0 | 742 745 / 683 683 | 13 / 10 | same | ok |
| 8 | 14/14 | 894.3 | 848.7 | -45.6 | -5.1 | 897 893 / 849 848 | 17 / 24 | same | ok |
| 9 | 14/14 | 1428.3 | 1313.2 | -115.0 | -8.1 | 1433 1416 / 1309 1317 | 83 / 69 | same | ok |
| 10 | 14/14 | 906.2 | 873.4 | -32.8 | -3.6 | 908 902 / 873 874 | 25 / 21 | same | ok |
| 11 | 14/14 | 175.5 | 175.3 | -0.2 | -0.1 | 176 174 / 176 173 | 53 / 14 | same | ok |
| 12 | 14/14 | 703.9 | 681.6 | -22.3 | -3.2 | 705 703 / 682 682 | 13 / 3 | same | ok |
| 13 | 14/14 | 1270.7 | 1270.6 | -0.2 | -0.0 | 1269 1272 / 1267 1271 | 38 / 186 | same | ok |
| 14 | 14/14 | 695.3 | 647.0 | -48.4 | -7.0 | 695 695 / 643 654 | 30 / 51 | same | ok |
| 15 | 14/14 | 531.6 | 531.1 | -0.4 | -0.1 | 531 532 / 531 531 | 4 / 4 | same | ok |
| 16 | 14/14 | 304.7 | 283.5 | -21.1 | -6.9 | 305 305 / 282 284 | 18 / 6 | same | ok |
| 17 | 14/14 | 496.7 | 496.5 | -0.2 | -0.0 | 497 497 / 497 497 | 21 / 20 | same | ok |
| 18 | 14/14 | 1102.0 | 1018.9 | -83.0 | -7.5 | 1104 1102 / 1020 1009 | 26 / 35 | same | ok |
| 19 | 14/14 | 867.0 | 867.5 | +0.4 | +0.0 | 867 867 / 867 868 | 14 / 14 | same | ok |
| 20 | 14/14 | 767.3 | 768.5 | +1.3 | +0.2 | 768 767 / 768 769 | 59 / 54 | same | ok |
| 21 | 14/14 | 1419.6 | 1052.2 | -367.5 | -25.9 | 1425 1418 / 1051 1054 | 46 / 27 | same | ok |
| 22 | 14/14 | 410.2 | 365.9 | -44.3 | -10.8 | 410 410 / 366 366 | 33 / 4 | same | ok |
| sum | | 15317 | 14363 | -954 | -6.23 | | | | none worse |
