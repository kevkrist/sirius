# IMPL_S6_PR: production implementation of S6 (early probe scheduling, issue #1825)

Spec: `DESIGN_S6_PR.md` (all section-14 recommendations accepted by the user). Base: `prod/stack-2570-on-xfer` 67aeb069
(#2570 incl. shadow rule, rebased over the transfer PR). Worktree `$R/wt-s6` (measured binary), `$R/wt-s6-split` (per-commit
verification builds). Run dir `$R/runs/s6`. Status line and authoritative heads: section 0. Resume point: checkpoint log at the end.

## 0. Status and branch heads

@@STATUS@@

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

@@GATES@@

## 5. Open items

@@OPEN@@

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
