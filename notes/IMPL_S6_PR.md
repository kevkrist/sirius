# IMPL_S6_PR: production implementation of S6 (early probe scheduling, issue #1825)

Spec: `DESIGN_S6_PR.md` (all section-14 recommendations accepted by the user). Base: `prod/stack-2570-on-xfer` 67aeb069
(#2570 incl. shadow rule, rebased over the transfer PR). Worktree `$R/wt-s6` (measured binary), `$R/wt-s6-split` (per-commit
verification builds). Run dir `$R/runs/s6`. Status line and authoritative heads: section 0. Resume point: checkpoint log at the end.

## 0. Status and branch heads

**DONE (implementation + gates), not yet reviewed.** 2026-11-28 22:05 UTC.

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
| Pressure (Q6, TEST configs only) | early probe output under pressure: refusal or completion with downgrade, no OOM failure, results equal | see 4.4: 15 (query, config) pairs at 20 / 16 / 12 / 11 / 10 GB per GPU: all rc 0, all results equal to base, hundreds of downgrade lines, OOM reschedules in both arms. **No `memory_refused` occurred in an engine run** | PASS for "completes under pressure"; the refusal path is covered by unit tests only |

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

## 5. Open items

1. **Review cycle not done here.** Plan step 12 (reviewer agent: liveness, lock / notification ordering, teardown, memory
   progress) is the orchestrator's next step; nothing in this branch has been reviewed by another agent.
2. **G7 is marginal** (q18 +3.9 GiB in one of two processes against a 3.5 GiB bound). The growth is the buffered probe output
   of q18's join without a Publication Plan, which the design expects; no pressure exists at 19.6 of 85.5 GiB.
3. **`memory_refused` never happened in an engine run** (benchmark config: tightest headroom 40.7 GiB; TEST configs: the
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
